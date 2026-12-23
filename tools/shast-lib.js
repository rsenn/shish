/* shast-lib.js - shish AST, JSON <-> binary
 *
 * toBinary(json, strip) turns the JSON that "shparse" prints into the bytes
 * "shparse -S" writes (src/tree_ser.h), toJSON(bytes) does the reverse. Pure
 * functions on JSON values and Uint8Array: no fs, no process, so it runs on
 * qjsm, node, bun, deno and in a browser. The command line is shast.js.
 * Numbers above 2^53 lose precision on the way through JSON.parse().
 */

const MAGIC = [0, 0x41, 0x53, 0x54, 2];
/* last magic byte of a blob with inline strings, which has no atom table */
const INLINE_VERSION = 3;

const isBinary = b => MAGIC.slice(0, -1).every((v, i) => b[i] == v) && (b[4] == MAGIC[4] || b[4] == INLINE_VERSION);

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
const F_BGND = 1, F_POSIX = 2, F_HAS_IN = 4, F_HAS_LOC = 8, F_HAS_VARN = 16, F_HAS_NAME = 32, F_WRAP = 64;

/* field types, in the order the fields are stored in a record:
 *   L  child chain, JSON array        N  single child node
 *   u  unsigned number (hex: JSON shows "0x..")
 *   z  signed number, zigzag          s  string; opt: the field may be absent,
 *   0  constant zero, not in the JSON    its presence is a flag bit
 *   always: the key is written even when empty
 */
const L = (k, always, nul) => ({ t: 'L', k, always, nul }),
  /* a list stored in place, right after the record's other fields */
  I = (k, always) => ({ t: 'L', k, always, inline: 1 }),
  N = k => ({ t: 'N', k }),
  U = (k, hex, opt) => ({ t: 'u', k, hex, opt }),
  Z = k => ({ t: 'z', k }),
  S = (k, bit) => ({ t: 's', k, bit }),
  B = k => ({ t: 'N', k, inline: 1 });

/* the branches of a binary node follow it, two records without a count */
const binary = [B('left'), B('right')];
const unary = [N('node')];

const SCHEMA = {
  /* vars, args and rdir in place, as one list told apart by kind */
  simple_command: { f: [], inplace: 1 },
  pipeline: { f: [U('ncmd'), I('cmds', 1)] },
  not: { f: [L('cmds', 1)] },
  time: { f: [L('cmds', 1)] },
  and: { f: binary },
  or: { f: binary },
  subshell: { f: [L('rdir'), I('cmds', 1)] },
  brace_group: { f: [L('rdir'), I('cmds', 1)] },
  for_clause: { f: [L('rdir'), I('cmds', 1), L('args', 1), S('varn', F_HAS_VARN)], loc: 1 },
  case_clause: { f: [L('rdir'), L('word', 1), I('list', 1)] },
  case_item: { f: [L('pats', 1), I('cmds', 1)] },
  /* test, cmd0 and maybe cmd1 follow as a list */
  if_clause: { f: [L('rdir')], branches: 1 },
  while_clause: { f: [L('rdir'), B('test'), I('cmds', 1)] },
  until_clause: { f: [L('rdir'), B('test'), I('cmds', 1)] },
  function_definition: { f: [S('name', F_HAS_NAME), I('body', 1)], loc: 1 },
  list: { f: [L('rdir'), I('cmds', 1)] },
  word: { f: [U('flag', 1, 1), I('list')] },
  assignment: { f: [U('flag', 1, 1), I('list')] },
  redirect: { f: [U('flag'), Z('fdes'), L('word', 1), { t: '0', k: '_' }, L('delim')] },
  string: { f: [U('flag', 1), S('stra')], loc: 1 },
  parameter_expansion: { f: [U('flag', 1), S('name', F_HAS_NAME), L('word', 1, 1), Z('numb')], loc: 1 },
  command_substitution: { f: [U('flag', 1), I('list', 1)] },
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

/* a branch read back: the list node around no or several nodes is dropped */
const unwrap = n => (n.wrap ? n.cmds : [n]);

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

/* the writer of the C side, ported: atoms most used first, lists written
 * children before their parent, a reference is the offset of a list + 1
 */
function toBinary(roots, strip, inline) {
  const atoms = new Map();
  let out, base;

  /* the atom index of s; the first pass counts, the later ones look up */
  const intern = s => {
    let a = atoms.get(s);

    if(!a) atoms.set(s, (a = { s, bytes: enc.encode(s), count: 0, index: 0 }));

    a.count++;
    return a.index;
  };

  /* appends the list of the nodes l: count, then their records */
  const emit = l => {
    if(!l.length) return 0;

    const records = l.map(record);
    const ref = base + out.length + 1;

    for(const v of uleb(records.length)) out.push(v);
    for(const r of records) for(const v of r) out.push(v);

    return ref;
  };

  const record = n => {
    const sch = SCHEMA[n.kind];

    if(!sch) throw new Error(`unknown node kind '${n.kind}'`);

    const id = KINDS.indexOf(n.kind);
    const f = [], late = []; /* late: in-place lists, after all other fields */
    let flags = 0;

    if(id < N_ARG && n.bgnd) flags |= F_BGND;
    if(n.kind == 'time' && n.posix) flags |= F_POSIX;
    if(n.kind == 'for_clause' && n.has_in) flags |= F_HAS_IN;
    if(n.wrap) flags |= F_WRAP;

    for(const d of sch.f)
      switch(d.t) {
        case 'L': {
          const l = quoted(kids(n[d.k]));

          if(d.inline) late.push(() => [...uleb(l.length), ...l.flatMap(record)]);
          else f.push(emit(l));
          break;
        }
        case 'N':
          if(d.inline) late.push(() => branch(n[d.k]));
          else f.push(emit(kids(n[d.k])));

          break;
        case 'u': f.push(d.hex ? parseInt(n[d.k] ?? 0) : n[d.k] ?? 0); break;
        case 'z': f.push(zigzag(signed(n[d.k] ?? 0))); break;
        case '0': f.push(0); break;
        case 's':
          if(d.bit && n[d.k] == null) break;

          flags |= d.bit ?? 0;
          if(inline) {
            const bytes = enc.encode(n[d.k] ?? '');

            f.push([...uleb(bytes.length), ...bytes]);
          } else f.push(intern(n[d.k] ?? ''));
          break;
      }

    if(sch.inplace) {
      const l = [...kids(n.vars).map(v => ({ ...v, kind: 'assignment' })), ...kids(n.args), ...kids(n.rdir)];

      f.push([...uleb(l.length), ...l.flatMap(record)]);
    }

    if(sch.branches)
      late.push(() => {
        const l = [n.test, n.cmd0, ...(kids(n.cmd1).length ? [n.cmd1] : [])];

        return [...uleb(l.length), ...l.flatMap(branch)];
      });

    const loc = sch.loc && !strip ? parseLoc(n.loc) : null;

    if(loc) {
      flags |= F_HAS_LOC;
      f.push(loc[0], loc[1], n.range ? n.range[0] : 0);
    }

    /* an inline string is already bytes */
    return [id, flags, ...f, ...late.map(build => build())].flatMap(v => (Array.isArray(v) ? v : uleb(v)));
  };

  /* one record; no or several nodes go into a list node */
  const branch = v => {
    const l = kids(v);

    return record(l.length == 1 ? l[0] : { kind: 'list', cmds: l, wrap: 1 });
  };

  const root = quoted(kids(roots));

  let table = [];

  if(!inline) {
    /* first pass: only the atoms */
    out = [];
    base = 0;
    emit(root);

    const sorted = [...atoms.values()].sort((a, b) => b.count - a.count || a.bytes.length - b.bytes.length || cmp(a.bytes, b.bytes));

    table = uleb(sorted.length);
    sorted.forEach((a, i) => {
      a.index = i;
      table.push(...uleb(a.bytes.length), ...a.bytes);
    });
  }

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

  return Uint8Array.from([...MAGIC.slice(0, -1), inline ? INLINE_VERSION : MAGIC[4], ...uleb(rootOff), ...table, ...out]);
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

  const inline = bytes[origin - 1] == INLINE_VERSION;
  const rootOff = read();
  const atoms = [];

  /* len bytes at p */
  const text = len => dec.decode(bytes.subarray(p, (p += len)));

  for(let n = inline ? 0 : read(); n > 0; n--) atoms.push(text(read()));

  /* the record at p */
  const node = () => {
    const id = read(), flags = read();
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id}`);

    const n = { kind }, v = {};

    for(const d of sch.f)
      if(!d.inline && !(d.bit && !(flags & d.bit))) v[d.k ?? ''] = d.t == 's' && inline ? text(read()) : read();

    const loc = flags & F_HAS_LOC ? [read(), read(), read()] : null;

    for(const d of sch.f) if(d.inline) v[d.k] = d.t == 'N' ? unwrap(node())[0] : records();

    const branches = sch.branches ? records().map(unwrap) : null;

    if(sch.inplace) {
      const to = { redirect: 'rdir', assignment: 'vars' };
      const all = records();

      for(const key of ['rdir', 'vars', 'args']) {
        const l = all.filter(c => (to[c.kind] ?? 'args') == key);

        if(l.length) n[key] = l;
      }

      /* only now: renaming while sorting would list them in args too */
      n.vars?.forEach(c => (c.kind = 'word'));
    }

    if(id < N_ARG && (flags & F_BGND || BGND.has(kind))) n.bgnd = flags & F_BGND ? 1 : 0;
    if(flags & F_POSIX) n.posix = 1;
    if(flags & F_HAS_IN) n.has_in = 1;

    for(const d of sch.f) {
      const x = v[d.k ?? ''];

      switch(d.t) {
        case 'L': {
          const l = chain(d.inline ? x : list(x));

          if(l.length) n[d.k] = l;
          else if(d.nul) n[d.k] = null;
          else if(d.always) n[d.k] = l;

          break;
        }
        case 'N':
          if(x) n[d.k] = d.inline ? x : list(x)[0];

          break;
        case 'u': if(!d.hex) n[d.k] = x; else if(x || !d.opt) n[d.k] = '0x' + x.toString(16); break;
        case 'z':
          /* "numb" is only there for a positional parameter, $1 .. ${99} (S_ARG) */
          if(d.k != 'numb' || (parseInt(n.flag) & 0xf0) == 0x70) n[d.k] = unzigzag(x);

          break;
        case 's': if(x !== undefined) n[d.k] = inline ? x : atoms[x]; break;
      }
    }

    if(flags & F_WRAP) n.wrap = 1;

    if(branches) {
      const [test, cmd0, cmd1] = branches;

      if(test.length) n.test = test[0];
      n.cmd0 = cmd0;
      if(cmd1) n.cmd1 = cmd1;
    }

    if(loc) n.loc = `${loc[0]}:${loc[1]}`;

    return n;
  };

  /* the records of the list at p: count, records */
  const records = () => {
    const l = [];

    for(let n = read(); n > 0; n--) l.push(node());

    return l;
  };

  /* the nodes of the list at offset ref - 1, counted from the end of the magic */
  const list = ref => {
    if(!ref) return [];

    const save = p;

    p = origin + ref - 1;

    const l = records();

    p = save;
    return l;
  };

  const chain = l => {
    /* the chunks quoted() puts back are left out, as the writer does */
    const hidden = (c, i) => c.kind == 'string' && c.flag == '0x1' && c.stra == '' && (isDq(l[i - 1]) || isDq(l[i + 1]));

    return l.length == 1 ? l : l.filter((c, i) => !hidden(c, i));
  };

  return chain(list(rootOff));
}

/* ---- dump ------------------------------------------------------------- */

const FLAG_NAMES = ['bgnd', 'posix', 'has_in', 'has_loc', 'has_varn', 'has_name', 'wrap'];
/* the same without opts.keys, as "<name,loc>", "<>" for none */
const FLAG_SHORT = ['bgnd', 'posix', 'in', 'loc', 'varn', 'name', 'wrap'];

/* the kind column of a record, as wide as the longest name */
const KIND_WIDTH = Math.max(...KINDS.map(k => k.length));

const hex = (v, w = 1) => v.toString(16).padStart(w, '0');

/* ANSI colours: the kind is bold, the fields of a record walk once round
 * the rainbow in steps of 5 of its 12 hues (xterm-256 cube colours at
 * medium lightness): flags red, then cyan, violet, yellow, ... */
const BOLD = '1', DIM = '90';
const HUES = [203, 215, 227, 155, 83, 79, 80, 75, 105, 141, 207, 205];
/* every 5th hue of 12, so neighbours are far apart on the wheel and all 12 get used */
const hue = i => `38;5;${HUES[(i * 5) % HUES.length]}`;

/* names of the .flag bits: R_* (src/redir.h) and S_* (src/expand.h) */
const R_NAMES = ['IN', 'OUT', 'OPEN', 'DUP', 'HERE', 'STRIP', 'APPEND', 'CLOBBER', 'NOW'];
const S_TABLE = ['', 'DQUOTED', 'SQUOTED', 'EXPR'];
const S_SPECIAL = ['', 'ARGC', 'ARGV', 'ARGVS', 'EXITCODE', 'FLAGS', 'BGEXCODE', 'ARG', 'PID'];
const S_VAR = ['', 'ASGNDEF', 'ERRNULL', 'ALTERNAT', 'RSSFX', 'RLSFX', 'RSPFX', 'RLPFX', 'RANGE'];
/* from 0x1000 on */
const S_BITS = ['STRLEN', 'NULL', 'NOSPLIT', 'ESCAPED', 'GLOB', 'ARITH', 'BQUOTE', 'HEREDOC', 'QUOTEDEMPTY'];

/* "OUT|DUP"; bits without a name are shown in hex */
function symbols(kind, v) {
  let names, rest;

  if(kind == 'redirect') {
    names = R_NAMES.filter((n, i) => v & (1 << i));
    rest = v >>> R_NAMES.length;
    rest <<= R_NAMES.length;
  } else {
    names = [S_TABLE[v & 15], S_SPECIAL[(v >> 4) & 15], S_VAR[(v >> 8) & 15], ...S_BITS.filter((n, i) => v & (0x1000 << i))].filter(x => x);
    rest = v >>> (12 + S_BITS.length);
    rest <<= 12 + S_BITS.length;
  }

  if(rest) names.push('0x' + hex(rest));

  return names.join('|');
}

/* the union node member a JSON key stands for, where the two differ */
const MEMBER = { not: { cmds: 'pipeline' }, time: { cmds: 'pipeline' }, paren_expr: { tree: 'node' } };

/* the kinds of a word and its parts: they take the colour of what owns them */
const WORDY = new Set(['word', 'assignment', 'string', 'parameter_expansion', 'command_substitution', 'arithmetic_expansion']);
/* one bold rainbow colour per other kind (they repeat among the arithmetic operators) */
const RAINBOW = [196, 202, 208, 214, 220, 226, 190, 154, 118, 82, 46, 48, 50, 51, 45, 39, 33, 27, 63, 99, 135, 171, 207, 201, 199, 197];
const OWNERS = KINDS.filter(k => !WORDY.has(k));
const kindColor = kind => `1;38;5;${RAINBOW[(OWNERS.indexOf(kind) * 7) % RAINBOW.length]}`;

/* an objdump-like listing: offset from the start of the blob, the bytes of
 * one frame (the magic, the root field, the atom table, then each list
 * count and node record), and what the frame means. A list is shown as the
 * union node member holding it (.cmds[2]), a reference as @offset of one.
 *
 *   opts.keys   every value as key=value
 *   otherwise   .flag bits by name, strings bare, "line:column @offset"
 *   opts.color  the bytes of a field and its text get the same colour */
function dump(bytes, opts = {}) {
  /* a referenced list comes before the record naming it: a first pass collects
   * the names, and which record of which list each list belongs to */
  const labels = new Map(), owners = new Map();

  listing(bytes, {}, labels, owners);
  return listing(bytes, opts, labels, owners);
}

function listing(bytes, opts, labels, owners) {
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
      .map(([t, c, , , whole]) => {
        /* 0: a node or member name stays plain, its bytes are coloured */
        if(whole === 0) return t;
        if(whole) return paint(c, t);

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

  if(!isBinary(bytes)) throw new Error('not a binary AST');

  const inline = bytes[origin - 1] == INLINE_VERSION;
  const quote = t => JSON.stringify(t.length > 40 ? t.slice(0, 40) + '...' : t);

  p = origin;
  frame(0, [['magic', DIM, 0, p]]);

  let from = p;
  const rootOff = read();

  frame(from, [['root', BOLD, 0, 0], [ref(rootOff), hue(1), from, p]]);

  if(rootOff) labels.set(origin + rootOff - 1, 'root');

  const atoms = [];
  let natoms = 0;

  if(!inline) {
    from = p;
    natoms = read();
    frame(from, [['atoms', BOLD, 0, 0], [`${natoms}`, hue(2), from, p]]);
  }

  for(let i = 0; i < natoms; i++) {
    from = p;

    const len = read(), at = p;
    const text = dec.decode(bytes.subarray(p, p + len));

    p += len;
    atoms.push(text);
    frame(from, [[`atom #${i}`, BOLD, 0, 0], [`len=${len}`, hue(3), from, at], [quote(text), hue(9), at, p]]);
  }

  const depth = at => (owners.has(at) ? depth(owners.get(at).list) + 1 : 0);
  /* of the nearest owning record that is no part of a word */
  const color = at => {
    const o = owners.get(at);

    return !o ? BOLD : WORDY.has(o.kind) ? color(o.list) : kindColor(o.kind);
  };

  /* the unfinished lists, innermost last */
  const open = [];

  /* member: of a list in place; a simple command's (null) is tallied instead */
  const count = member => {
    const at = p, v = read();
    let text;

    if(member === undefined) member = labels.get(at);

    if(member === 'if') text = v == 3 ? '.test .cmd0 .cmd1' : '.test .cmd0';
    else if(member === null) text = labels.get(at) ?? '.args[0]';
    else text = `${member == 'root' ? '' : '.'}${member ?? '?'}[${v}]`;

    /* a label starts in the column of the record that owns the list */
    frame(at, [[' '.repeat(Math.max(0, depth(at) - 1)) + text, color(at), at, p, 0]]);
    open.push({ left: v, at, tally: member === null ? {} : null });
  };

  while(p < bytes.length) {
    while(open.length && !open[open.length - 1].left) {
      const { then } = open.pop();

      /* the list after a loop's test */
      if(then) {
        owners.set(p, then.owner);
        count(then.member);
      }
    }

    if(!open.length) {
      count();
      continue;
    }

    const list = open[open.length - 1];

    list.left--;
    from = p;

    const id = read(), idEnd = p, flags = read(), flagsEnd = p;
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id} at ${hex(from, width)}`);

    if(list.tally) {
      const member = kind == 'redirect' ? 'rdir' : kind == 'assignment' ? 'vars' : 'args';

      list.tally[member] = (list.tally[member] ?? 0) + 1;
      labels.set(
        list.at,
        ['vars', 'args', 'rdir']
          .filter(k => list.tally[k])
          .map(k => `.${k}[${list.tally[k]}]`)
          .join(' '),
      );
    }

    const names = FLAG_NAMES.filter((n, i) => flags & (1 << i));
    const short = FLAG_SHORT.filter((n, i) => flags & (1 << i)).reverse();
    const out = [[(' '.repeat(depth(list.at)) + kind).padEnd(KIND_WIDTH + 2), WORDY.has(kind) ? color(list.at) : kindColor(kind), from, idEnd, 0]];

    if(opts.keys) out.push([`flags=${hex(flags)}${names.length ? '[' + names.join(',') + ']' : ''}`, hue(0), idEnd, flagsEnd]);
    else out.push([`<${short.join(',')}>`, hue(0), idEnd, flagsEnd, true]);
    let n = 1;

    for(const d of sch.f) {
      if((d.bit && !(flags & d.bit)) || d.inline) continue;

      const f = p, v = read(), c = hue(n++);
      const k = MEMBER[kind]?.[d.k] ?? d.k;
      let t = '', whole = false;

      switch(d.t) {
        case 'L':
        case 'N':
          if(v) {
            labels.set(origin + v - 1, k);
            owners.set(origin + v - 1, { kind, list: list.at });
          }

          t = `${k}=${ref(v)}`;
          break;
        case 'u':
          if(k == 'flag' && !opts.keys) {
            t = symbols(kind, v);
            whole = true;
          } else t = `${k}=${d.hex ? '0x' + hex(v) : v}`;

          break;
        case 'z': t = `${k == 'fdes' && !opts.keys ? 'fd' : k}=${unzigzag(v)}`; break;
        case 's': {
          const text = quote(inline ? dec.decode(bytes.subarray(p, (p += v))) : (atoms[v] ?? '?'));

          if(k == 'stra' && !opts.keys) {
            t = text;
            whole = true;
          } else t = `${k}=${opts.keys && !inline ? `#${v} ` : ''}${text}`;

          break;
        }
        case '0': t = 'unused=0'; break;
      }

      if(t) out.push([t, c, f, p, whole]);
    }

    if(flags & F_HAS_LOC) {
      const f = p, line = read(), column = read(), c = hue(n++), at = p, offset = read();
      const bare = !opts.keys;

      out.push([bare ? `${line}:${column}` : `loc=${line}:${column}`, c, f, at, bare]);
      out.push([bare ? `@${offset}` : `offset=${offset}`, hue(n++), at, p, bare]);
    }

    frame(from, out);

    const member = sch.f.find(d => d.inline && d.t == 'L')?.k;

    /* branches without a count: a binary node's two, a loop's test */
    const branches = sch.f.filter(d => d.inline && d.t == 'N').length;

    if(branches) {
      const owner = { kind, list: list.at };

      owners.set(p, owner);
      open.push({ left: branches, at: p, tally: null, then: member && { owner, member } });
      continue;
    }

    /* p is where the count of an in-place list starts */
    if(sch.inplace || sch.branches || member) owners.set(p, { kind, list: list.at });

    if(sch.inplace) count(null);
    else if(sch.branches) count('if');
    else if(member) count(MEMBER[kind]?.[member] ?? member);
  }

  return lines.join('\n') + '\n';
}

export { MAGIC, KINDS, isBinary, toBinary, toJSON, dump };
