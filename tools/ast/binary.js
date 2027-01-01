/* ast/binary.js - reader and writer of the shish binary AST (src/tree_ser.h)
 *
 * toStream(json, strip) writes a stream, one blob a command.
 * toBinary(json, strip, inline) turns the tree that "shparse" prints into the
 * bytes "shparse -S" writes, toJSON(bytes) does the reverse. Pure functions on
 * JSON values and Uint8Array: no fs, no process, so it runs on qjsm, node, bun,
 * deno and in a browser. Numbers above 2^53 lose precision on the way.
 */

const MAGIC = [0, 0x41, 0x53, 0x54, 2];
/* last magic byte of a blob with inline strings, which has no atom table */
const INLINE_VERSION = 3;
/* last magic byte of a stream (shparse -T): chunks, each a length and an inline
 * blob of one command, ended by a length of 0 */
const STREAM_VERSION = 4;

const isBinary = b => MAGIC.slice(0, -1).every((v, i) => b[i] == v) && (b[4] == MAGIC[4] || b[4] == INLINE_VERSION || b[4] == STREAM_VERSION);

/* the chunks of a stream, as [from, to) in bytes: each an inline blob */
function chunks(bytes) {
  const found = [];
  let p = MAGIC.length;

  for(;;) {
    let len = 0, mul = 1, b;

    do {
      if(p >= bytes.length) throw new Error('truncated binary AST');

      b = bytes[p++];
      len += (b & 127) * mul;
      mul *= 128;
    } while(b & 128);

    if(!len) return found;
    if(p + len > bytes.length || bytes[p + MAGIC.length - 1] != INLINE_VERSION) throw new Error('bad chunk in the binary AST stream');

    found.push([p, p + len]);
    p += len;
  }
}

/* node kinds, in the order of enum kind (src/tree.h) and ast_names[] */
const KINDS = `simple_command pipeline and or not time list subshell brace_group for_clause
case_clause case_item if_clause while_clause until_clause function_definition word assignment
redirect string command_substitution parameter_expansion arithmetic_expansion number paren_expr
conditional_expr logical_or logical_and bitwise_or bitwise_xor bitwise_and equal not_equal
less_than greater_than greater_equal less_equal shift_left shift_right add subtract multiply
divide modulo exponent unary_minus unary_plus logical_not bitwise_not pre_decrement
pre_increment post_decrement post_increment assign add_assign sub_assign mul_assign div_assign
mod_assign shl_assign shr_assign and_assign xor_assign or_assign`.split(/\s+/);

const NODE_NAMES=`N_SIMPLECMD N_PIPELINE N_AND N_OR N_NOT N_TIME N_LIST N_SUBSHELL N_BRACEGROUP 
N_FOR N_CASE N_CASENODE N_IF N_WHILE N_UNTIL N_FUNCTION N_ARG N_ASSIGN N_REDIR N_ARGSTR N_ARGCMD
N_ARGPARAM N_ARGARITH A_NUM A_PAREN A_TERNARY A_COMMA A_OR A_AND A_BITOR A_BITXOR A_BITAND A_EQ A_NE
A_LT A_GT A_GE A_LE A_SHL A_SHR A_ADD A_SUB A_MUL A_DIV A_MOD A_EXP A_UNARYMINUS A_UNARYPLUS
A_NOT A_BNOT A_PREDECR A_PREINCR A_POSTDECR A_POSTINCR A_VASSIGN A_VADD A_VSUB A_VMUL A_VDIV
A_VMOD A_VSHL A_VSHR A_VBITAND A_VBITXOR A_VBITOR`.split(/\s+/g)

const N_ARG = KINDS.indexOf('word');

/* flag bits of a node record (NODE_F_* in src/tree_ser.h) */
const F_HAS_LOC = 1, F_HAS_NAME = 2, F_HAS_WORD = 4, F_WRAP = 8, F_HAS_VARN = 16, F_HAS_IN = 32, F_BGND = 64, F_POSIX = 128, F_FALLTHRU = 256;
/* a record starts with kind + flags * KINDS_SPAN (TREE_SER_KIND_BITS) */
const KINDS_SPAN = 64;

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
  /* the count of cmds is ncmd */
  pipeline: { f: [I('cmds', 1)] },
  /* a branch that the JSON writes as an array */
  not: { f: [{ t: 'N', k: 'cmds', inline: 1, array: 1 }] },
  time: { f: [{ t: 'N', k: 'cmds', inline: 1, array: 1 }] },
  and: { f: binary },
  or: { f: binary },
  subshell: { f: [L('rdir'), I('cmds', 1)] },
  brace_group: { f: [L('rdir'), I('cmds', 1)] },
  for_clause: { f: [L('rdir'), I('cmds', 1), L('args', 1), S('varn', F_HAS_VARN)], loc: 1 },
  case_clause: { f: [L('rdir'), { t: 'N', k: 'word', inline: 1, array: 1 }, I('list', 1)] },
  case_item: { f: [I('pats', 1), I('cmds', 1)] },
  /* test, cmd0 and maybe cmd1 follow as a list */
  if_clause: { f: [L('rdir')], branches: 1 },
  while_clause: { f: [L('rdir'), B('test'), I('cmds', 1)] },
  until_clause: { f: [L('rdir'), B('test'), I('cmds', 1)] },
  function_definition: { f: [S('name', F_HAS_NAME), I('body', 1)], loc: 1 },
  list: { f: [L('rdir'), I('cmds', 1)] },
  word: { f: [I('list')] },
  assignment: { f: [I('list')] },
  redirect: { f: [U('flag'), Z('fdes'), { t: 'N', k: 'word', inline: 1, array: 1, bit: F_HAS_WORD, always: 1, parts: 1 }, { t: '0', k: '_' }, L('delim')] },
  string: { f: [U('flag', 1), S('stra')], loc: 1 },
  parameter_expansion: { f: [U('flag', 1), S('name', F_HAS_NAME), { t: 'N', k: 'word', inline: 1, array: 1, bit: F_HAS_WORD, nul: 1 }, Z('numb')], loc: 1 },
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
const unwrap = n => (!n.wrap ? [n] : n.kind == 'word' ? (n.list ?? []) : n.cmds);

/* "word": null (a ${x} without a word) and a missing list are the same thing */
const kids = v => (Array.isArray(v) ? v : v ? [v] : []);

/* "file:line:col" or "line:col" -> [file, line, column] */
const parseLoc = s => {
  const m = /^(?:(.*):)?(\d+):(\d+)$/s.exec(s ?? '');

  return m ? [m[1] ?? '', +m[2], +m[3]] : null;
};

/* the first node inside v that has a position */
function firstLocated(v) {
  if(!v || typeof v != 'object') return null;
  if(parseLoc(v.loc)) return v;

  for(const k in v) {
    const n = firstLocated(v[k]);

    if(n) return n;
  }

  return null;
}

/* "file:line:column" of the "<<<", "<(" or ">(" of node n, '' if unknown.
 * n has no position of its own: the operator is the last one in source (the
 * script bytes) before the first part inside n. Without source, that part */
function extensionPosition(n, source) {
  const inner = firstLocated(n);

  if(!inner) return '';

  let [file, line, column] = parseLoc(inner.loc);

  if(source && inner.range) {
    const op = enc.encode(n.kind == 'redirect' ? '<<<' : parseInt(n.flag) & 0x200000 ? '<(' : '>(');
    let at = inner.range[0];

    while(at >= 0 && !op.every((c, i) => source[at + i] == c)) at--;

    if(at >= 0) {
      const before = source.subarray(0, at);

      line = before.reduce((count, c) => count + (c == 10), 1);
      column = at - before.lastIndexOf(10);
    }
  }

  return `${file ? file + ':' : ''}${line}:${column}`;
}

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

/* the first number of a comment, an item of a command list: that of a
 * simple_command with has_word, which none has (TREE_SER_COMMENT) */
const COMMENT = F_HAS_WORD * KINDS_SPAN;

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

  /* a string field: an atom index, or length and bytes */
  const string = s => {
    if(!inline) return intern(s);

    const bytes = enc.encode(s);

    return [...uleb(bytes.length), ...bytes];
  };

  const comment = n => {
    const [file, line, column] = (!strip && parseLoc(n.loc)) || ['', 0, 0];

    return [COMMENT, string(file), line, column, line ? (n.range?.[0] ?? 0) : 0, string(n.stra ?? '')].flatMap(v => (Array.isArray(v) ? v : uleb(v)));
  };

  const record = n => {
    if(n.kind == 'comment') return comment(n);

    const sch = SCHEMA[n.kind];

    if(!sch) throw new Error(`unknown node kind '${n.kind}'`);

    /* <<<word, <(list), >(list): shish would run these as <word and $(list) */
    if(parseInt(n.flag ?? 0) & (n.kind == 'redirect' ? 0x200 : n.kind == 'command_substitution' ? 0x600000 : 0))
      throw Object.assign(new Error('a binary AST cannot hold a here-string or process substitution'), { node: n });

    /* shish would take "a+=b" for the variable "a+" */
    if(n.vars && kids(n.vars).some(v => /^\w+\+=/.test(kids(v.list ?? v)[0]?.stra ?? '')))
      throw new Error('a binary AST cannot hold a "+=" assignment');

    const id = KINDS.indexOf(n.kind);
    const f = [], late = []; /* late: in-place lists, after all other fields */
    let flags = 0;

    if(id < N_ARG && n.bgnd) flags |= F_BGND;
    if(n.kind == 'time' && n.posix) flags |= F_POSIX;
    if(n.kind == 'for_clause' && n.has_in) flags |= F_HAS_IN;
    if(n.wrap) flags |= F_WRAP;
    if(n.kind == 'case_item' && n.fallthru) flags |= F_FALLTHRU;

    for(const d of sch.f)
      switch(d.t) {
        case 'L': {
          const l = quoted(kids(n[d.k]));

          if(d.inline) late.push(() => [...uleb(l.length), ...l.flatMap(record)]);
          else f.push(emit(l));
          break;
        }
        case 'N':
          if(d.bit && !kids(n[d.k]).length) break;

          flags |= d.bit ?? 0;

          if(d.inline) late.push(() => (d.parts ? word : branch)(n[d.k]));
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
      const [file, line, column] = loc;
      const bytes = inline ? enc.encode(file) : null;

      f.push(inline ? [...uleb(bytes.length), ...bytes] : intern(file), line, column, n.range ? n.range[0] : 0);
    }

    /* an inline string is already bytes */
    return [id + flags * KINDS_SPAN, ...f, ...late.map(build => build())].flatMap(v => (Array.isArray(v) ? v : uleb(v)));
  };

  /* one record; no or several nodes go into a list node */
  const branch = v => {
    const l = kids(v);

    return record(l.length == 1 ? l[0] : { kind: 'list', cmds: l, wrap: 1 });
  };

  /* a chain of word parts is written as a word node */
  const word = v => {
    const l = quoted(kids(v));

    return record(l.length == 1 && l[0].kind == 'word' ? l[0] : { kind: 'word', list: l, wrap: 1 });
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
      table.push(...uleb(a.bytes.length));
      for(const b of a.bytes) table.push(b);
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

/* the stream "shparse -T" writes: the magic, then each top-level command as an inline blob
 * behind its length, then a length of 0. Comments between commands are not written. */
function toStream(roots, strip) {
  const out = [...MAGIC.slice(0, -1), STREAM_VERSION];

  for(const root of roots.filter(r => r.kind != 'comment')) {
    const blob = toBinary([root], strip, true);

    out.push(...uleb(blob.length));
    for(const b of blob) out.push(b);
  }

  return Uint8Array.from([...out, 0]);
}

const cmp = (a, b) => {
  for(let i = 0; i < a.length; i++) if(a[i] != b[i]) return a[i] - b[i];
  return 0;
};

/* ---- binary -> JSON -------------------------------------------------- */

/* kinds whose JSON always carries "bgnd", as the writer prints it */
const BGND = new Set(['simple_command', 'pipeline', 'and', 'or', 'case_clause', 'if_clause', 'while_clause', 'until_clause']);

/* per blob: the atom table and where it ends */
const atomTables = new WeakMap();

function toJSON(bytes, at) {
  if(bytes[MAGIC.length - 1] == STREAM_VERSION) return chunks(bytes).flatMap(([from, to]) => toJSON(bytes.subarray(from, to)));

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
  let atoms = [];

  /* len bytes at p */
  const text = len => dec.decode(bytes.subarray(p, (p += len)));

  if(at !== undefined && atomTables.has(bytes)) atoms = atomTables.get(bytes);
  else {
    for(let n = inline ? 0 : read(); n > 0; n--) atoms.push(text(read()));

    atomTables.set(bytes, atoms);
  }

  /* the record at p */
  const node = () => {
    const head = read(), id = head % KINDS_SPAN, flags = Math.floor(head / KINDS_SPAN);
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(head == COMMENT) {
      const string = () => (inline ? text(read()) : atoms[read()]);
      const file = string(), line = read(), column = read();

      read(); /* the offset: toJSON() gives no ranges */

      return { kind: 'comment', ...(line ? { loc: `${file ? file + ':' : ''}${line}:${column}` } : {}), stra: string() };
    }

    if(!sch) throw new Error(`bad node kind ${id}`);

    const n = { kind }, v = {};

    for(const d of sch.f)
      if(!d.inline && !(d.bit && !(flags & d.bit))) v[d.k ?? ''] = d.t == 's' && inline ? text(read()) : read();

    const loc = flags & F_HAS_LOC ? [inline ? text(read()) : atoms[read()], read(), read(), read()] : null;

    for(const d of sch.f) if(d.inline && !(d.bit && !(flags & d.bit))) v[d.k] = d.t != 'N' ? records() : d.array ? unwrap(node()) : unwrap(node())[0];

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
    if(flags & F_FALLTHRU) n.fallthru = 1;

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
          else if(d.nul) n[d.k] = null;
          else if(d.always) n[d.k] = [];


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

    if(kind == 'pipeline') n.ncmd = n.cmds.length;
    if(loc) n.loc = `${loc[0] ? loc[0] + ':' : ''}${loc[1]}:${loc[2]}`;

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

  /* at: only the record at that offset */
  if(at !== undefined) {
    p = at;
    return node();
  }

  return chain(list(rootOff));
}

export { MAGIC, INLINE_VERSION, STREAM_VERSION, chunks, toStream, isBinary, KINDS, NODE_NAMES, F_HAS_LOC, KINDS_SPAN, SCHEMA, unzigzag, dec, COMMENT, toJSON, toBinary, extensionPosition };
