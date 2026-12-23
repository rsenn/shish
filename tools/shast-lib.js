/* shast-lib.js - shish AST, JSON <-> binary
 *
 * toBinary(json, strip) turns the JSON that "shparse" prints into the bytes
 * "shparse -S" writes (src/tree_ser.h), toJSON(bytes) does the reverse. Pure
 * functions on JSON values and Uint8Array: no fs, no process, so it runs on
 * qjsm, node, bun, deno and in a browser. The command line is shast.js.
 * Numbers above 2^53 lose precision on the way through JSON.parse().
 */

const MAGIC = [0, 0x41, 0x53, 0x54, 1];

/* node kinds, in the order of enum kind (src/tree.h) and ast_names[] */
const KINDS = `simple_command pipeline and or not time list subshell brace_group for_clause
case_clause case_item if_clause while_clause until_clause function_definition word assignment
redirect string command_substitution parameter_expansion arithmetic_expansion number paren_expr
conditional_expr logical_or logical_and bitwise_or bitwise_xor bitwise_and equal not_equal
less_than greater_than greater_equal less_equal shift_left shift_right add subtract multiply
divide modulo exponent unary_minus unary_plus logical_not bitwise_not pre_decrement
pre_increment post_decrement post_increment assign add_assign sub_assign mul_assign div_assign
mod_assign shl_assign shr_assign and_assign xor_assign or_assign`.split(/\s+/);

const N_ARG = KINDS.indexOf('word');

/* flag bits of a node record (NODE_F_* in src/tree_ser.h) */
const F_BGND = 1, F_POSIX = 2, F_HAS_IN = 4, F_HAS_LOC = 8, F_HAS_VARN = 16, F_HAS_NAME = 32;

/* field types, in the order the fields are stored in a record:
 *   L  child chain, JSON array        N  single child node
 *   u  unsigned number (hex: JSON shows "0x..")
 *   z  signed number, zigzag          s  string; opt: the field may be absent,
 *   0  constant zero, not in the JSON    its presence is a flag bit
 *   always: the key is written even when empty
 */
const L = (k, always, nul) => ({ t: 'L', k, always, nul }),
  N = k => ({ t: 'N', k }),
  U = (k, hex, opt) => ({ t: 'u', k, hex, opt }),
  Z = k => ({ t: 'z', k }),
  S = (k, bit) => ({ t: 's', k, bit });

const binary = [N('left'), N('right')];
const unary = [N('node')];

const SCHEMA = {
  simple_command: { f: [L('rdir'), L('vars'), L('args')] },
  pipeline: { f: [U('ncmd'), L('cmds', 1)] },
  not: { f: [L('cmds', 1)] },
  time: { f: [L('cmds', 1)] },
  and: { f: binary },
  or: { f: binary },
  subshell: { f: [L('rdir'), L('cmds', 1)] },
  brace_group: { f: [L('rdir'), L('cmds', 1)] },
  for_clause: { f: [L('rdir'), L('cmds', 1), L('args', 1), S('varn', F_HAS_VARN)], loc: 1 },
  case_clause: { f: [L('rdir'), L('list', 1), L('word', 1)] },
  case_item: { f: [L('pats', 1), L('cmds', 1)] },
  if_clause: { f: [L('rdir'), L('cmd0', 1), L('cmd1'), N('test')] },
  while_clause: { f: [L('rdir'), L('cmds', 1), N('test')] },
  until_clause: { f: [L('rdir'), L('cmds', 1), N('test')] },
  function_definition: { f: [S('name', F_HAS_NAME), L('body', 1)], loc: 1 },
  list: { f: [L('rdir'), L('cmds', 1)] },
  word: { f: [U('flag', 1, 1), L('list')] },
  assignment: { f: [U('flag', 1, 1), L('list')] },
  redirect: { f: [U('flag'), Z('fdes'), L('word', 1), { t: '0', k: '_' }, L('delim')] },
  string: { f: [U('flag', 1), S('stra')], loc: 1 },
  parameter_expansion: { f: [U('flag', 1), S('name', F_HAS_NAME), L('word', 1, 1), Z('numb')], loc: 1 },
  command_substitution: { f: [U('flag', 1), L('list', 1)] },
  arithmetic_expansion: { f: [U('flag', 1), L('tree', 1)] },
  number: { f: [Z('num'), U('base')] },
  paren_expr: { f: [N('tree')] },
  conditional_expr: { f: [N('cond'), N('ontrue'), N('onfalse')] },
};

for(const k of KINDS.slice(KINDS.indexOf('logical_or'), KINDS.indexOf('unary_minus'))) SCHEMA[k] = { f: binary };
for(const k of KINDS.slice(KINDS.indexOf('unary_minus'), KINDS.indexOf('assign'))) SCHEMA[k] = { f: unary };
for(const k of KINDS.slice(KINDS.indexOf('assign'))) SCHEMA[k] = { f: binary };

/* a substitution inside double quotes sits between two quoted strings, empty
 * ones if need be: they make "$x" one empty field, not none. The JSON writer
 * leaves these out, so they are put back
 */
const SUBST = new Set(['parameter_expansion', 'command_substitution', 'arithmetic_expansion']);
const dq = n => n && n.kind == 'string' && parseInt(n.flag ?? 0) & 1;
const isDq = n => n && SUBST.has(n.kind) && parseInt(n.flag ?? 0) & 1;
const hole = () => ({ kind: 'string', flag: '0x1', stra: '' });

function quoted(l) {
  const r = [];

  l.forEach((n, i) => {
    const q = SUBST.has(n.kind) && parseInt(n.flag ?? 0) & 1;

    if(q && !dq(r[r.length - 1])) r.push(hole());

    r.push(n);

    if(q && !dq(l[i + 1])) r.push(hole());
  });

  return r;
}

/* "word": null (a ${x} without a word) and a missing list are the same thing */
const kids = v => (Array.isArray(v) ? v : v ? [v] : []);

/* "file:line:col" or "line:col" -> [line, column] */
const parseLoc = s => {
  const m = /(\d+):(\d+)$/.exec(s ?? '');

  return m ? [+m[1], +m[2]] : null;
};

/* a signed int the writer printed as uint64 comes back as 2^64 - n */
const signed = v => (v >= 2 ** 63 ? -1 : v >= 2 ** 31 && v < 2 ** 32 ? v - 2 ** 32 : v);
const zigzag = v => (v < 0 ? -2 * v - 1 : 2 * v);
const unzigzag = v => (v % 2 ? -(v + 1) / 2 : v / 2);

const enc = new TextEncoder(), dec = new TextDecoder();

const uleb = v => {
  const out = [];

  do {
    let b = v % 128;

    v = Math.floor(v / 128);
    out.push(v ? b | 128 : b);
  } while(v);

  return out;
};

/* ---- JSON -> binary -------------------------------------------------- */

/* the writer of the C side, ported: atoms most used first, records written
 * children before their parent, a record refers to another by offset + 1
 */
function toBinary(roots, strip) {
  const atoms = new Map();
  let out, base, err;

  /* the atom index of s; the first pass counts, the later ones look up */
  const intern = s => {
    let a = atoms.get(s);

    if(!a) atoms.set(s, (a = { s, bytes: enc.encode(s), count: 0, index: 0 }));

    a.count++;
    return a.index;
  };

  /* a chain is written from its last node back, as the C side does by
   * recursion, but in a loop: a script has thousands of top-level lists
   */
  const emit = n => {
    const chain = [];

    for(; n; n = n.next) chain.push(n);

    let next = 0;

    for(let i = chain.length; i-- > 0; ) next = record(chain[i], next);

    return next;
  };

  const record = (n, next) => {
    const sch = SCHEMA[n.kind];

    if(!sch) throw new Error(`unknown node kind '${n.kind}'`);

    const id = KINDS.indexOf(n.kind);
    const f = [];
    let flags = 0;

    if(id < N_ARG && n.bgnd) flags |= F_BGND;
    if(n.kind == 'time' && n.posix) flags |= F_POSIX;
    if(n.kind == 'for_clause' && n.has_in) flags |= F_HAS_IN;

    for(const d of sch.f)
      switch(d.t) {
        case 'L': f.push(emit(link(n[d.k]))); break;
        case 'N': f.push(emit(n[d.k])); break;
        case 'u': f.push(d.hex ? parseInt(n[d.k] ?? 0) : n[d.k] ?? 0); break;
        case 'z': f.push(zigzag(signed(n[d.k] ?? 0))); break;
        case '0': f.push(0); break;
        case 's':
          if(d.bit && n[d.k] == null) break;

          flags |= d.bit ?? 0;
          f.push(intern(n[d.k] ?? ''));
          break;
      }

    const loc = sch.loc && !strip ? parseLoc(n.loc) : null;

    if(loc) {
      flags |= F_HAS_LOC;
      f.push(loc[0], loc[1], n.range ? n.range[0] : 0);
    }

    const ref = base + out.length + 1;

    for(const v of [id, flags, next, ...f]) out.push(...uleb(v));

    return ref;
  };

  /* an array of nodes becomes a chain through .next, the way the parser links them */
  const link = v => {
    const l = quoted(kids(v));

    l.forEach((n, i) => (n.next = l[i + 1]));
    return l[0];
  };

  const root = link(roots);

  /* first pass: only the atoms */
  out = [];
  base = 0;
  emit(root);

  const sorted = [...atoms.values()].sort((a, b) => b.count - a.count || a.bytes.length - b.bytes.length || cmp(a.bytes, b.bytes));
  const table = uleb(sorted.length);

  sorted.forEach((a, i) => {
    a.index = i;
    table.push(...uleb(a.bytes.length), ...a.bytes);
  });

  /* offsets count from the end of the magic, so they depend on the width
   * of the root offset: write again until the assumed width holds
   */
  let rootOff = 0;

  for(base = table.length + 1; ; ) {
    out = [];
    rootOff = emit(root);

    const b = table.length + uleb(rootOff).length;

    if(b == base) break;
    base = b;
  }

  return Uint8Array.from([...MAGIC, ...uleb(rootOff), ...table, ...out]);
}

const cmp = (a, b) => {
  for(let i = 0; i < a.length; i++) if(a[i] != b[i]) return a[i] - b[i];
  return 0;
};

/* ---- binary -> JSON -------------------------------------------------- */

/* kinds whose JSON always carries "bgnd", as the writer prints it */
const BGND = new Set(['simple_command', 'pipeline', 'and', 'or', 'case_clause', 'if_clause', 'while_clause', 'until_clause']);

function toJSON(bytes) {
  const origin = MAGIC.length;
  let p = origin;

  const read = () => {
    let v = 0, mul = 1, b;

    do {
      if(p >= bytes.length) throw new Error('truncated binary AST');

      b = bytes[p++];
      v += (b & 127) * mul;
      mul *= 128;
    } while(b & 128);

    return v;
  };

  const rootOff = read();
  const atoms = [];

  for(let n = read(); n > 0; n--) {
    const len = read();

    atoms.push(dec.decode(bytes.subarray(p, p + len)));
    p += len;
  }

  /* a record sits at offset - 1, counted from the end of the magic; its
   * .next is left as the offset until chain() has followed it
   */
  const node = ref => {
    p = origin + ref - 1;

    const id = read(), flags = read(), next = read();
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id}`);

    const n = { kind }, v = {};

    for(const d of sch.f)
      if(!(d.bit && !(flags & d.bit))) v[d.k ?? ''] = read();

    const loc = flags & F_HAS_LOC ? [read(), read(), read()] : null;

    if(id < N_ARG && (flags & F_BGND || BGND.has(kind))) n.bgnd = flags & F_BGND ? 1 : 0;
    if(flags & F_POSIX) n.posix = 1;
    if(flags & F_HAS_IN) n.has_in = 1;

    for(const d of sch.f) {
      const x = v[d.k ?? ''];

      switch(d.t) {
        case 'L': {
          const l = chain(x);

          if(l.length) n[d.k] = l;
          else if(d.nul) n[d.k] = null;
          else if(d.always) n[d.k] = l;

          break;
        }
        case 'N':
          if(x) {
            n[d.k] = node(x);
            delete n[d.k].next;
          }

          break;
        case 'u': if(!d.hex) n[d.k] = x; else if(x || !d.opt) n[d.k] = '0x' + x.toString(16); break;
        case 'z':
          /* "numb" is only there for a positional parameter, $1 .. ${99} (S_ARG) */
          if(d.k != 'numb' || (parseInt(n.flag) & 0xf0) == 0x70) n[d.k] = unzigzag(x);

          break;
        case 's': if(x !== undefined) n[d.k] = atoms[x]; break;
      }
    }

    if(loc) n.loc = `${loc[0]}:${loc[1]}`;

    n.next = next;
    return n;
  };

  const chain = ref => {
    const l = [];

    for(let n = ref && node(ref); n; ) {
      const nx = n.next;

      delete n.next;
      l.push(n);
      n = nx ? node(nx) : null;
    }

    /* the chunks quoted() puts back are left out, as the writer does */
    const hidden = (c, i) => c.kind == 'string' && c.flag == '0x1' && c.stra == '' && (isDq(l[i - 1]) || isDq(l[i + 1]));

    return l.length == 1 ? l : l.filter((c, i) => !hidden(c, i));
  };

  return chain(rootOff);
}

/* ---- dump ------------------------------------------------------------- */

const FLAG_NAMES = ['bgnd', 'posix', 'has_in', 'has_loc', 'has_varn', 'has_name'];

/* the kind column of a record, as wide as the longest name */
const KIND_WIDTH = Math.max(...KINDS.map(k => k.length));

const hex = (v, w = 1) => v.toString(16).padStart(w, '0');

/* ANSI colours: the kind is bold, the fields of a record walk once round
 * the rainbow in steps of 5 of its 12 hues (xterm-256 cube colours at
 * medium lightness): flags red, next cyan, then violet, yellow, ... */
const BOLD = '1', DIM = '90';
const HUES = [203, 215, 227, 155, 83, 79, 80, 75, 105, 141, 207, 205];
/* every 5th hue of 12, so neighbours are far apart on the wheel and all 12 get used */
const hue = i => `38;5;${HUES[(i * 5) % HUES.length]}`;

/* an objdump-like listing: offset from the start of the blob, the bytes of
 * one frame (the magic, the root field, the atom table, then each node
 * record), and what the frame means. A reference is shown as @offset, the
 * offset of the record it points at. With opts.color the bytes of a field
 * and the name of the key that describes it get the same colour */
function dump(bytes, opts = {}) {
  const lines = [];
  const origin = MAGIC.length;
  const width = Math.max(4, hex(bytes.length).length);
  const paint = (c, t) => (opts.color && c ? `\x1b[${c}m${t}\x1b[0m` : t);
  let p = 0;

  /* a frame is a list of [text, color, from, to]: the text of one field,
   * its colour and the bytes it was read from. Bytes go 8 to a row, the
   * text on the first row */
  const frame = (from, parts) => {
    const col = [];

    for(const [, c, f, t] of parts) for(let i = f; i < t; i++) col[i] = c;

    /* key=value: only the key is coloured */
    const text = parts
      .map(([t, c]) => {
        const m = /^(\w+)(=.*)$/s.exec(t);

        /* a bare value (@0094, 9, "text") has no name to colour */
        return m ? paint(c, m[1]) + m[2] : c == BOLD || c == DIM ? paint(c, t) : t;
      })
      .join(' ');

    for(let o = from; o < p || o == from; o += 8) {
      const end = Math.min(o + 8, p);
      const row = [...bytes.subarray(o, end)].map((b, i) => paint(col[o + i], hex(b, 2))).join(' ');
      const pad = ' '.repeat(23 - Math.max(0, (end - o) * 3 - 1));

      lines.push(`${hex(o, width)}  ${row}${pad}  ${o == from ? text : ''}`.trimEnd());
    }
  };

  const read = () => {
    let v = 0, mul = 1, b;

    do {
      if(p >= bytes.length) throw new Error('truncated binary AST');

      b = bytes[p++];
      v += (b & 127) * mul;
      mul *= 128;
    } while(b & 128);

    return v;
  };

  const ref = v => (v ? `@${hex(origin + v - 1, width)}` : '-');

  if(!MAGIC.every((b, i) => bytes[i] == b)) throw new Error('not a binary AST');

  p = origin;
  frame(0, [['magic', DIM, 0, p]]);

  let from = p;
  const rootOff = read();

  frame(from, [['root', BOLD, 0, 0], [ref(rootOff), hue(1), from, p]]);

  from = p;

  const natoms = read();

  frame(from, [['atoms', BOLD, 0, 0], [`${natoms}`, hue(2), from, p]]);

  const atoms = [];

  for(let i = 0; i < natoms; i++) {
    from = p;

    const len = read(), at = p;
    const text = dec.decode(bytes.subarray(p, p + len));

    p += len;
    atoms.push(text);
    frame(from, [[`atom #${i}`, BOLD, 0, 0], [`len=${len}`, hue(3), from, at], [JSON.stringify(text.length > 40 ? text.slice(0, 40) + '...' : text), hue(9), at, p]]);
  }

  while(p < bytes.length) {
    from = p;

    const id = read(), idEnd = p, flags = read(), flagsEnd = p, next = read(), nextEnd = p;
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id} at ${hex(from, width)}`);

    const names = FLAG_NAMES.filter((n, i) => flags & (1 << i));
    const out = [
      [kind.padEnd(KIND_WIDTH), BOLD, from, idEnd],
      [`flags=${hex(flags)}${names.length ? '[' + names.join(',') + ']' : ''}`, hue(0), idEnd, flagsEnd],
      [`next=${ref(next)}`, hue(1), flagsEnd, nextEnd],
    ];
    let n = 2;

    for(const d of sch.f) {
      if(d.bit && !(flags & d.bit)) continue;

      const f = p, v = read(), c = hue(n++);
      let t = '';

      switch(d.t) {
        case 'L':
        case 'N': t = `${d.k}=${ref(v)}`; break;
        case 'u': t = `${d.k}=${d.hex ? '0x' + hex(v) : v}`; break;
        case 'z': t = `${d.k}=${unzigzag(v)}`; break;
        case 's': t = `${d.k}=#${v} ${JSON.stringify(atoms[v] ?? '?')}`; break;
        case '0': t = 'unused=0'; break;
      }

      out.push([t, c, f, p]);
    }

    if(flags & F_HAS_LOC) {
      const f = p, line = read(), column = read(), c = hue(n++), at = p, offset = read();

      out.push([`loc=${line}:${column}`, c, f, at]);
      out.push([`offset=${offset}`, hue(n++), at, p]);
    }

    frame(from, out);
  }

  return lines.join('\n') + '\n';
}

export { MAGIC, KINDS, toBinary, toJSON, dump };
