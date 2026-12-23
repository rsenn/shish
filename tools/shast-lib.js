/* shast-lib.js - shish AST, JSON <-> binary
 *
 * toBinary(json, strip) turns the JSON that "shparse" prints into the bytes
 * "shparse -S" writes (src/tree_ser.h), toJSON(bytes) does the reverse. Pure
 * functions on JSON values and Uint8Array: no fs, no process, so it runs on
 * qjsm, node, bun, deno and in a browser. The command line is shast.js.
 * Numbers above 2^53 lose precision on the way through JSON.parse().
 */

const SEXTANTS=[ 0x20, 0x1fb00, 0x1fb03, 0x1fb04, 0x1fb0f, 0x1fb10, 0x1fb13, 0x258c, 0x1fb01, 0x1fb02, 0x1fb05, 0x1fb06, 0x1fb11, 0x1fb12, 0x1fb14, 0x1fb15, 0x1fb07, 0x1fb08, 0x1fb0b, 0x1fb0c, 0x1fb16, 0x1fb17, 0x1fb1a, 0x1fb1b, 0x1fb09, 0x1fb0a, 0x1fb0d, 0x1fb0e, 0x1fb18, 0x1fb19, 0x1fb1c, 0x1fb1d, 0x1fb1e, 0x1fb1f, 0x1fb22, 0x1fb23, 0x1fb2e, 0x1fb2f, 0x1fb32, 0x1fb33, 0x1fb20, 0x1fb21, 0x1fb24, 0x1fb25, 0x1fb30, 0x1fb31, 0x1fb34, 0x1fb35, 0x1fb26, 0x1fb27, 0x1fb2a, 0x1fb2b, 0x1fb36, 0x1fb37, 0x1fb3a, 0x1fb3b, 0x1fb28, 0x1fb29, 0x1fb2c, 0x1fb2d, 0x1fb38, 0x1fb39, 0x1fb3c, 0x2588 ].map(n => String.fromCodePoint(n));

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

const NODE_NAMES=`N_SIMPLECMD N_PIPELINE N_AND N_OR N_NOT N_TIME N_LIST N_SUBSHELL N_BRACEGROUP 
N_FOR N_CASE N_CASENODE N_IF N_WHILE N_UNTIL N_FUNCTION N_ARG N_ASSIGN N_REDIR N_ARGSTR N_ARGCMD
N_ARGPARAM N_ARGARITH A_NUM A_PAREN A_TERNARY A_OR A_AND A_BITOR A_BITXOR A_BITAND A_EQ A_NE
A_LT A_GT A_GE A_LE A_SHL A_SHR A_ADD A_SUB A_MUL A_DIV A_MOD A_EXP A_UNARYMINUS A_UNARYPLUS
A_NOT A_BNOT A_PREDECR A_PREINCR A_POSTDECR A_POSTINCR A_VASSIGN A_VADD A_VSUB A_VMUL A_VDIV
A_VMOD A_VSHL A_VSHR A_VBITAND A_VBITXOR`.split(/\s+/g)

const N_ARG = KINDS.indexOf('word');

/* flag bits of a node record (NODE_F_* in src/tree_ser.h) */
const F_HAS_LOC = 1, F_HAS_NAME = 2, F_HAS_WORD = 4, F_WRAP = 8, F_HAS_VARN = 16, F_HAS_IN = 32, F_BGND = 64, F_POSIX = 128;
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
      f.push(loc[0], loc[1], n.range ? n.range[0] : 0);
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

function toJSON(bytes, at) {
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
    const head = read(), id = head % KINDS_SPAN, flags = Math.floor(head / KINDS_SPAN);
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id}`);

    const n = { kind }, v = {};

    for(const d of sch.f)
      if(!d.inline && !(d.bit && !(flags & d.bit))) v[d.k ?? ''] = d.t == 's' && inline ? text(read()) : read();

    const loc = flags & F_HAS_LOC ? [read(), read(), read()] : null;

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

  /* at: only the record at that offset */
  if(at !== undefined) {
    p = at;
    return node();
  }

  return chain(list(rootOff));
}

/* ---- dump ------------------------------------------------------------- */

const FLAG_NAMES = ['has_loc', 'has_name', 'has_word', 'wrap', 'has_varn', 'has_in', 'bgnd', 'posix'];
/* the same without opts.keys, as "name,loc" */
const FLAG_SHORT = ['loc', 'name', 'word', 'wrap', 'varn', 'in', 'bgnd', 'posix'];
const SHORT_ORDER = ['word', 'wrap', 'name', 'varn', 'loc', 'in', 'posix', 'bgnd'];

/* the kind column of a record, as wide as the longest name */
const KIND_WIDTH = Math.max(...KINDS.map(k => k.length));

/* the tree (the shape toJSON() returns and "shparse" prints) back to shell
 * source, as src/tree/tree_cat.c does, one command a line.
 *
 *   hooks.token(text, role, node)  every piece of the output; role: keyword,
 *                                  operator, redirect, quote, string,
 *                                  expansion, name, number
 *   hooks.node(node, next)         around a node, next() is its default text
 *   hooks.newline(depth)           a line break; hooks.indent: one level */
const ARITH = {
  logical_or: '||', logical_and: '&&', bitwise_or: '|', bitwise_xor: '^', bitwise_and: '&', equal: '==', not_equal: '!=',
  less_than: '<', greater_than: '>', greater_equal: '>=', less_equal: '<=', shift_left: '<<', shift_right: '>>', add: '+',
  subtract: '-', multiply: '*', divide: '/', modulo: '%', exponent: '**', assign: '=', add_assign: '+=', sub_assign: '-=',
  mul_assign: '*=', div_assign: '/=', mod_assign: '%=', shl_assign: '<<=', shr_assign: '>>=', and_assign: '&=',
  xor_assign: '^=', or_assign: '|=',
};
const PREFIX = { unary_minus: '-', unary_plus: '+', logical_not: '!', bitwise_not: '~', pre_decrement: '--', pre_increment: '++' };
const POSTFIX = { post_decrement: '--', post_increment: '++' };
const VSUBST = ['-', '=', '?', '+', '%', '%%', '#', '##'];

const flagsOf = n => parseInt(n?.flag ?? 0);
const quoting = n => (n.kind == 'word' ? 0 : flagsOf(n) & 3);

/* a here-document delimiter as the line that ends the body */
const literal = parts => parts.map(p => (p.kind == 'word' ? literal(p.list ?? []) : (p.stra ?? '').replace(/\\(.)/gs, '$1'))).join('');

function print(tree, hooks = {}) {
  const indent = hooks.indent ?? '  ';
  const token = hooks.token ?? (t => t);
  const newline = hooks.newline ?? (depth => '\n' + indent.repeat(depth));
  /* here-document bodies wait until the line they belong to ends */
  let here = [], backquotes = 0, braced = 0;

  const flush = () => here.splice(0).join('');
  const line = depth => (here.length ? '\n' + flush() + newline(depth).replace(/^\n/, '') : newline(depth));

  /* a malformed expression ("$((--))") leaves an operand out */
  const node = (n, depth) => (!n ? '' : hooks.node ? hooks.node(n, () => emit(n, depth)) : emit(n, depth));

  /* statements: each on a line of its own, or separated on one line */
  /* not join(): a line break writes the here-documents waiting by then */
  const block = (l, depth) => l.reduce((out, c, i) => out + (i ? line(depth) : '') + node(c, depth) + (c.bgnd ? token(' &', 'operator', c) : ''), '');
  const inline = (l, depth) =>
    l.map((c, i) => node(c, depth) + (c.bgnd ? token(' &', 'operator', c) : '') + (i + 1 < l.length ? (c.bgnd ? ' ' : token('; ', 'operator', c)) : '')).join('');
  /* a list node stands for its statements */
  const list = v => (Array.isArray(v) ? v : v ? [v] : []);
  const statements = v => list(v).flatMap(c => (c.kind == 'list' && !c.rdir && !c.bgnd ? list(c.cmds) : [c]));
  /* a condition and the keyword after it: "&" ends a statement as ";" does */
  const condition = (v, then, depth, n) => {
    const l = statements(v);

    return inline(l, depth) + token(l[l.length - 1]?.bgnd ? ' ' : '; ', 'operator', n) + token(then, 'keyword', n);
  };
  /* "keyword\n  body\nend" */
  const body = (cmds, depth) => line(depth + 1) + block(statements(cmds), depth + 1) + line(depth);

  /* word parts, the quoted ones between their quotes */
  const word = (parts, depth) => {
    let out = '', open = 0;

    for(let [i, p] of parts.entries()) {
      const q = quoting(p), next = parts[i + 1];

      /* "$R" before a name character needs its braces */
      if(p.kind == 'parameter_expansion' && !(flagsOf(p) & 0xf0) && next?.kind == 'string' && quoting(next) == q && /^\w/.test(next.stra ?? '')) p = { ...p, braces: 1 };

      if(q != open) {
        if(open == 1 || open == 2) out += token(open == 1 ? '"' : "'", 'quote', p);
        if(q == 1 || q == 2) out += token(q == 1 ? '"' : "'", 'quote', p);
        open = q;
      }

      out += node(p, depth);
    }

    if(open == 1 || open == 2) out += token(open == 1 ? '"' : "'", 'quote', parts[parts.length - 1]);

    return out;
  };

  const words = (l, depth, sep = ' ') => list(l).map(w => node(w, depth)).join(sep);
  const redirects = (n, depth) => list(n.rdir).map(r => ' ' + node(r, depth)).join('');

  const string = n => {
    const table = flagsOf(n) & 3;
    const s = n.stra ?? '';

    if(table == 2) return s.replace(/\\(.)/gs, '$1');
    if(table == 1) return s.replace(/\\(.)/gs, (m, c) => ('"$`\\'.includes(c) ? m : c)).replace(/(?<!\\)((?:\\\\)*)(["$`])/g, '$1\\$2');

    /* "\if" is stored as "if" and the flag; a glob keeps its backslashes */
    const escaped = (flagsOf(n) & 0x18000) == 0x8000 && !s.includes('\\') && /^[\w~#{-]/.test(s) && !/^\w+=/.test(s);

    /* what was written as "\(" outside of quotes is stored bare */
    /* between "${" and "}" blanks and operators are literal as they are */
    return (escaped ? '\\' + s : s).replace(braced ? /\\.|["'`}]|\$(?=[\w({@*#?!$'"-])/gs : /\\.|["'`;&|<>() \t]|\$(?=[\w({@*#?!$'"-])/gs, m => (m.length > 1 ? m : '\\' + m));
  };

  const parameter = (n, depth) => {
    const f = flagsOf(n), special = f & 0xf0, op = f & 0x0f00;
    const name = special == 0x70 ? String(n.numb) : n.name;
    const braces = n.word != null || f & 0x1000 || op || n.braces || (special == 0x70 && n.numb > 9);
    const x = (t, role = 'expansion') => token(t, role, n);
    let out = '';

    if(!(f & 0x20000) || special || braces) out += x('$');
    if(braces) out += x('{');
    if(f & 0x1000) out += x('#');

    out += x(name, 'name');

    if(n.word != null || op) {
      if(op == 0x0800) out += x(':');
      else out += x((f & 0x2000 ? ':' : '') + VSUBST[op >> 8]);

      const w = list(n.word);

      /* a range is "offset:length", two words; anything else one */
      braced++;
      out += op == 0x0800 ? words(w, depth, x(':')) : word(w, depth);
      braced--;
    }

    if(braces) out += x('}');

    return out;
  };

  const redirect = (n, depth) => {
    const f = n.flag, x = t => token(t, 'redirect', n);
    let op = '';

    if((f & 1 && n.fdes != 0) || (f & 2 && n.fdes != 1)) op += String(n.fdes);
    if(f & 1) op += '<';
    if(f & 2) op += '>';
    if(f & 0x40) op += '>';
    if(f & 8) op += '&';
    if(f & 0x10) op += f & 0x20 ? '<-' : '<';

    if(n.delim) {
      const delim = list(n.delim);
      const quoted = delim.map(p => (p.kind == 'word' ? word(p.list ?? [], depth) : quoting(p) ? word([p], depth) : node(p, depth))).join('');
      const parts = list(n.word).flatMap(p => (p.kind == 'word' ? (p.list ?? []) : [p]));

      if(n.word) {
        /* unquoted delimiter: "$", "`" and "\" are live, literal ones need their backslash */
        const live = !delim.flatMap(p => (p.kind == 'word' ? (p.list ?? []) : [p])).some(p => flagsOf(p) & 0x800f);
        const text = parts.map(p => (p.kind == 'string' ? token(live ? (p.stra ?? '').replace(/[$`\\]/g, '\\$&') : (p.stra ?? ''), 'string', p) : node(p, depth))).join('');

        here.push(text + literal(delim) + '\n');
      }

      return x(op) + quoted;
    }

    if(f & 0x80) op += '|';

    return x(op) + word(list(n.word), depth);
  };

  const emit = (n, depth) => {
    const k = t => token(t, 'keyword', n);
    const o = t => token(t, 'operator', n);

    switch(n.kind) {
      case 'simple_command':
        return [...list(n.vars), ...list(n.args), ...list(n.rdir)].map(c => node(c, depth)).join(' ');
      case 'word':
      case 'assignment': return word(list(n.list), depth);
      case 'string': return token(string(n), 'string', n);
      case 'redirect': return redirect(n, depth);
      case 'parameter_expansion': return parameter(n, depth);
      case 'command_substitution': {
        const bq = flagsOf(n) & 0x40000 && !backquotes;

        if(bq) backquotes++;

        const before = here, outer = braced;

        here = [];
        braced = 0;

        let inner = inline(list(n.list), depth);

        if(here.length) inner += '\n' + flush();
        here = before;
        braced = outer;
        if(bq) backquotes--;

        const x = t => token(t, 'expansion', n);

        return bq ? x('`') + inner + x('`') : x(inner.startsWith('(') ? '$( ' : '$(') + inner + x(')');
      }
      case 'arithmetic_expansion': return token('$((', 'expansion', n) + words(n.tree, depth, ', ') + token('))', 'expansion', n);
      case 'number': return token((n.base == 8 ? '0' : n.base == 16 ? '0x' : '') + n.num.toString(n.base == 8 || n.base == 16 ? n.base : 10), 'number', n);
      case 'paren_expr': return o('(') + words(n.tree, depth, ', ') + o(')');
      case 'conditional_expr': return node(n.cond, depth) + o(' ? ') + node(n.ontrue, depth) + o(' : ') + node(n.onfalse, depth);
      case 'pipeline': return list(n.cmds).map(c => node(c, depth)).join(o(' | '));
      case 'and':
      case 'or': return node(n.left, depth) + o(n.kind == 'and' ? ' && ' : ' || ') + node(n.right, depth);
      case 'not': return k('! ') + inline(list(n.cmds), depth);
      case 'time': return k(n.posix ? 'time -p ' : 'time ') + inline(list(n.cmds), depth);
      case 'list': return inline(list(n.cmds), depth) + redirects(n, depth);
      case 'subshell': {
        const cmds = statements(n.cmds);
        const inner = cmds.length == 1 && !cmds[0].bgnd ? node(cmds[0], depth + 1) + (here.length ? line(depth) : '') : body(cmds, depth);

        return o(inner.startsWith('(') ? '( ' : '(') + inner + o(')') + redirects(n, depth);
      }
      case 'brace_group': return k('{') + body(n.cmds, depth) + k('}') + redirects(n, depth);
      case 'function_definition': return token(n.name, 'name', n) + o('() ') + list(n.body).map(c => node(c, depth)).join(' ');
      case 'for_clause': {
        const args = list(n.args);
        const items = args.length || n.has_in ? ' ' + k('in') + args.map(a => ' ' + node(a, depth)).join('') : '';

        return k('for ') + token(n.varn, 'name', n) + items + o('; ') + k('do') + body(n.cmds, depth) + k('done') + redirects(n, depth);
      }
      case 'while_clause':
      case 'until_clause':
        return k(n.kind == 'while_clause' ? 'while ' : 'until ') + condition(n.test, 'do', depth, n) + body(n.cmds, depth) + k('done') + redirects(n, depth);
      case 'if_clause': {
        let out = k('if ') + condition(n.test, 'then', depth, n) + body(n.cmd0, depth);
        let other = list(n.cmd1);

        while(other.length == 1 && other[0].kind == 'if_clause' && !other[0].rdir && !other[0].bgnd) {
          const e = other[0];

          out += k('elif ') + condition(e.test, 'then', depth, n) + body(e.cmd0, depth);
          other = list(e.cmd1);
        }

        if(other.length) out += k('else') + body(other, depth);

        return out + k('fi') + redirects(n, depth);
      }
      case 'case_clause': {
        const items = list(n.list)
          .map(i => line(depth + 1) + node(i, depth + 1))
          .join('');

        return k('case ') + word(list(n.word).flatMap(w => (w.kind == 'word' ? list(w.list) : [w])), depth) + ' ' + k('in') + items + line(depth) + k('esac') + redirects(n, depth);
      }
      case 'case_item': {
        const cmds = statements(n.cmds);

        return words(n.pats, depth, o('|')) + o(')') + (cmds.length ? line(depth + 1) + block(cmds, depth + 1) : '') + line(depth + 1) + o(';;');
      }
    }

    if(n.kind in ARITH) return node(n.left, depth) + o(` ${ARITH[n.kind]} `) + node(n.right, depth);

    if(n.kind in PREFIX) {
      const x = node(n.node, depth);

      return o(PREFIX[n.kind]) + (x[0] == PREFIX[n.kind].slice(-1) ? ' ' : '') + x;
    }

    if(n.kind in POSTFIX) return node(n.node, depth) + o(POSTFIX[n.kind]);

    throw new Error(`cannot print node kind '${n.kind}'`);
  };

  const roots = list(tree);
  const out = block(roots, 0);

  return here.length ? out + '\n' + flush() : out;
}

const hex = (v, w = 1) => v.toString(16).padStart(w, '0');

/* a mellow scheme on the xterm 256 palette, for a dark terminal:
 *
 *   structure  offsets, tree               greys, out of the way
 *   members    ".list[n]"                  deep blue
 *   names      commands / words and parts  bold blue / light grey
 *   values     strings, flags, numbers     sand, rose, teal
 *   positions  line : column, @offset      blue, light green, grey */
const BOLD = '1', DIM = '38;5;242';
const xterm = n => `38;5;${n}`;
const OFFSET = xterm(242), TREE = xterm(240), MEMBER_LABEL = '38;2;32;120;160', REF = xterm(245);
const COMMAND = `1;${xterm(111)}`, WORD = xterm(252);
const FLAGS = xterm(174), STRING = xterm(180), NUMBER = xterm(116);
const LINE = xterm(75), COLUMN = xterm(120);
/* the bytes of a string: its length, and each character on a dark ground */
const LENGTH = `${xterm(235)};48;5;139`, CHARACTER = `${xterm(180)};48;5;236`;
/* a count, a value or line:column; @offsets and 0x.. are none */
const DECIMAL = /^-?\d+(:\d+)?$/;
const QUOTED = /"(?:\\.|[^"\\])*"/g;
/* the other fields of a record, so ordered that neighbouring bytes contrast:
 * rose, orange, magenta, cyan, yellow, purple, white */
const HUES = [174, 214, 207, 51, 226, 141, 255];
const hue = i => xterm(HUES[i % HUES.length]);
/* where "line:column" starts in a dump, counted from 1 */
const LOC_COLUMN = 112;
/* the longest rendering of opts.source */
const SOURCE_WIDTH = 60;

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
/* an objdump-like listing: offset from the start of the blob, the bytes of
 * one frame (the magic, the root field, the atom table, then each list
 * count and node record), and what the frame means. A list is shown as the
 * union node member holding it (.cmds[2]), a reference as @offset of one.
 *
 *   opts.keys   every value as key=value, lists as .member[n] not "(n)"
 *   opts.flags  the flags of each record, "name,loc"
 *   opts.source  a parameter_expansion as shell text in place of its fields
 *   opts.numberBranches  "─1─" before each of several items of a list
 *   opts.nodeNames  N_SIMPLECMD (enum kind) for simple_command
 *   otherwise   .flag bits by name, strings bare, "line:column @offset"
 *   opts.color  the bytes of a field and its text get the same colour */
function dump(bytes, opts = {}) {
  /* a referenced list comes before the record naming it: a first pass collects
   * the names, and which record of which list each list belongs to */
  const labels = new Map(), owners = new Map();

  listing(bytes, { numberBranches: opts.numberBranches }, labels, owners);
  return listing(bytes, opts, labels, owners);
}

function listing(bytes, opts, labels, owners) {
  const lines = [];
  const origin = MAGIC.length;
  const width = Math.max(4, `${bytes.length}`.length);
  /* offsets into the blob, the first column and the references to it: decimal */
  const offset = v => `${v}`.padStart(width, '0');
  const paint = (c, t) => (opts.color && c ? `\x1b[${c}m${t}\x1b[0m` : t);
  let p = 0;

  /* a frame is a list of [text, color, from, to]: the text of one field,
   * its colour and the bytes it was read from. Bytes go 8 to a row, the
   * text on the first row */
  const number = v => {
    const [line, column] = v.split(':');

    return column === undefined ? paint(NUMBER, v) : `${paint(LINE, line)}:${paint(COLUMN, column)}`;
  };
  /* lines that end in a position: row, visible width of the text, columns */
  const tails = [];
  /* rows with a name: row, where the name starts, nesting, is it a node record */
  const names = [];
  /* byte index -> of a string's length (1) or one of its characters (0) */
  const literal = new Map();
  /* the length at from..at, the characters at at..to */
  const mark = (from, at, to) => {
    for(let i = from; i < to; i++) literal.set(i, i < at ? 1 : 0);
  };
  /* head: { end }, where a record's first number ends */
  const frame = (from, parts, head, tree) => {
    const col = [], tail = [];

    for(const [, c, f, t] of parts) for(let i = f; i < t; i++) col[i] = c;

    /* 6th element: not part of the text */
    tail.push(...parts.filter(x => x[5]));
    parts = parts.filter(x => !x[5] && x[0] !== '');
    /* a string gives way, so that no line runs past the positions */
    let over = parts.map(x => x[0]).join(' ').length - (LOC_COLUMN - 2 - (width + 2 + 31 + 2));

    for(const part of parts)
      part[0] = part[0].replace(QUOTED, q => {
        const cut = Math.min(over + 3, q.length - 8);

        if(over <= 0 || cut <= 3) return q;

        over -= cut - 3;
        return `${q.slice(0, -1 - cut)}..."`;
      });

    if(tail.length) tails.push({ row: lines.length, width: parts.map(x => x[0]).join(' ').length, tail });

    /* key=value: only the key is coloured */
    const text = parts
      .map(([t, c, , , whole]) => {
        /* 0: a node or member name stays plain, its bytes are coloured */
        /* a string: painted already */
        if(typeof whole == 'string') return whole;
        /* -1: the name of a record, not its indentation */
        if(whole === -1) return t.replace(/^( *)(─\d+─)?(\S+)/, (m, space, tag = '', name) => space + tag + paint(c, name));
        if(whole === 0) return t.replace(/^( *)([.(].*)$/, (m, space, label) => space + paint(MEMBER_LABEL, label));
        if(t[0] == '"') return paint(STRING, t);
        if(DECIMAL.test(t)) return number(t);
        if(whole) return paint(c, t);

        const m = /^(\w+)(=.*)$/s.exec(t);

        /* a bare value (@0094, 9) has no name to colour */
        if(m) {
          const value = m[2].slice(1);

          if(m[1] != 'offset' && DECIMAL.test(value)) return paint(c, m[1]) + '=' + number(value);

          return paint(c, m[1]) + m[2].replace(QUOTED, q => paint(STRING, q));
        }

        return c == BOLD || c == DIM ? paint(c, t) : t;
      })
      .join(' ');

    for(let o = from; o < p || o == from; o += 8) {
      const end = Math.min(o + 8, p);
      const cells = [];

      for(let i = o; i < end; i++) {
        const b = bytes[i], str = literal.get(i);
        const octal = b.toString(8).padStart(3, '0');

        if(str !== undefined) {
          /* a printable character as 'c' */
          const text = str == 0 && b >= 32 && b < 127 ? `'${String.fromCharCode(b)}'` : octal;

          cells.push({ text: paint(str ? LENGTH : CHARACTER, text), width: 3 });
          continue;
        }

        let text = paint(col[i], octal);

        /* a record's first number: kind in the low two digits of its first byte, flags above */
        if(head && i >= from && i < head.end) text = i == from ? paint(FLAGS, octal[0]) + paint(col[i], octal.slice(1)) : paint(FLAGS, octal);

        cells.push({ text, width: 3 });
      }

      const row = cells.map(c => c.text).join(' ');
      const pad = ' '.repeat(Math.max(0, 31 - cells.reduce((w, c) => w + c.width + 1, -1)));

      /* the offset only where a frame starts */
      const left = `${o == from ? paint(OFFSET, offset(o)) : ' '.repeat(width)}  ${row}${pad}  `;

      /* further rows of a frame only get the lines of the tree */
      if(tree) names.push({ ...tree, row: lines.length, left, more: o != from });
      lines.push(`${left}${o == from ? text : ''}`.trimEnd());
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

  const ref = v => (v ? `@${offset(origin + v - 1)}` : '-');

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

    mark(from, at, at + len);
    p += len;
    atoms.push(text);
    frame(from, [[`atom #${i}`, BOLD, 0, 0], [`len=${len}`, hue(3), from, at], [quote(text), hue(9), at, p]]);
  }

  /* the column of the tree where the items of a record's lists branch off; a
   * record numbered "─1─" (tag, its length) shifts them under its name */
  const branch = ({ list, tag }) => {
    const x = owners.has(list) ? branch(owners.get(list)) : -1;

    return tag ? x + 1 + tag : x + 2;
  };
  /* the lists being read */
  const open = [];
  const count = (member, then) => {
    const at = p, v = read();
    let text;

    if(member === undefined) member = labels.get(at);

    if(member === 'if') text = v == 3 ? '.test .cmd0 .cmd1' : '.test .cmd0';
    else if(member === null) text = labels.get(at) ?? '.args[0]';
    else text = `${member == 'root' ? '' : '.'}${member ?? '?'}[${v}]`;

    /* without opts.keys a member list is just its count */
    if(!opts.keys && member != 'root') text = `(${v})`;

    /* a label starts in the column of the record that owns the list */
    const indent = owners.has(at) ? branch(owners.get(at)) - 1 : 0;

    frame(at, [[' '.repeat(indent) + text, MEMBER_LABEL, at, p, 0]], undefined, { indent, node: false });
    open.push({ left: v, total: v, at, tally: member === null ? {} : null, then });
  };

  while(p < bytes.length) {
    while(open.length && !open[open.length - 1].left) {
      const { then } = open.pop();

      /* the list after a branch or a case item's patterns */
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

    const tag = opts.numberBranches && list.total > 1 ? `─${list.total - list.left}─` : '';
    const x = owners.has(list.at) ? branch(owners.get(list.at)) : -1;

    const head = read(), id = head % KINDS_SPAN, flags = Math.floor(head / KINDS_SPAN), idEnd = p, flagsEnd = p;
    const kind = KINDS[id], sch = SCHEMA[kind];

    if(!sch) throw new Error(`bad node kind ${id} at ${offset(from)}`);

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

    const fields = () => {
      /* shell text in the colours of the fields it stands for */
      const paints = { quote: hue(1), string: STRING };
      const node = toJSON(bytes, from);
      const hooks = { token: (t, role) => paint(paints[role] ?? hue(2), t), newline: () => '; ', indent: '' };
      let text = print([{ kind: 'word', list: [node] }], { ...hooks, token: t => t });

      if(text.length > SOURCE_WIDTH) return [text.slice(0, SOURCE_WIDTH - 3) + '...', paint(hue(2), text.slice(0, SOURCE_WIDTH - 3) + '...')];

      return [text, print([{ kind: 'word', list: [node] }], hooks)];
    };
    const names = FLAG_NAMES.filter((n, i) => flags & (1 << i));
    const short = SHORT_ORDER.filter(n => flags & (1 << FLAG_SHORT.indexOf(n)));
    const out = [[(' '.repeat(x + 1) + tag + (opts.nodeNames ? NODE_NAMES[id] : kind)).padEnd(KIND_WIDTH + 7), WORDY.has(kind) ? WORD : COMMAND, from, idEnd, -1]];

    if(opts.keys) out.push([`flags=${hex(flags)}${names.length ? '[' + names.join(',') + ']' : ''}`, hue(0), idEnd, flagsEnd]);
    else if(opts.flags && short.length) out.push([short.join(','), FLAGS, idEnd, flagsEnd, true]);
    let n = 1;
    const first = out.length;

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
            owners.set(origin + v - 1, { kind, list: list.at, tag: tag.length });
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
          if(inline) mark(f, p, p + v);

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

    if(opts.source && kind == 'parameter_expansion') {
      const [text, painted] = fields();

      /* the fields keep colouring their bytes, the text stands for them */
      out.slice(first).forEach(part => (part[0] = ''));
      out.push([text, '', 0, 0, painted]);
    }

    if(flags & F_HAS_LOC) {
      const f = p, line = read(), mid = p, column = read(), c = hue(n++), at = p, offset = read();
      const bare = !opts.keys;

      out.push([bare ? `${line}:${column}` : `loc=${line}:${column}`, bare ? '' : c, f, f, bare, bare]);
      out.push(['', LINE, f, mid]);
      out.push(['', COLUMN, mid, at]);
      n++;
      out.push([bare ? `@${offset}` : `offset=${offset}`, REF, at, p, bare, bare]);
      n++;
    }

    frame(from, out, { end: idEnd }, { x, indent: x + 1, node: true });

    const [member, second] = sch.f.filter(d => d.inline && d.t == 'L').map(d => MEMBER[kind]?.[d.k] ?? d.k);

    /* branches without a count: a binary node's two, a loop's test */
    const branches = sch.f.filter(d => d.inline && d.t == 'N' && !(d.bit && !(flags & d.bit))).length;

    if(branches) {
      const owner = { kind, list: list.at, tag: tag.length };

      owners.set(p, owner);
      open.push({ left: branches, total: branches, at: p, tally: null, then: member && { owner, member } });
      continue;
    }

    /* p is where the count of an in-place list starts */
    if(sch.inplace || sch.branches || member) owners.set(p, { kind, list: list.at, tag: tag.length });

    if(sch.inplace) count(null);
    else if(sch.branches) count('if');
    else if(member) count(member, second && { owner: { kind, list: list.at, tag: tag.length }, member: second });
  }

  /* the indentation of the names as a tree, from the last row up:
   * next holds the columns in which a node still follows */
  const next = new Set();
  const below = [];

  for(let i = names.length - 1; i >= 0; i--) {
    const { row, left, x, indent, node, more } = names[i];

    if(more) {
      below.push(names[i]);
      continue;
    }

    const art = Array.from({ length: indent }, (_, c) => (node && c == x ? (next.has(c) ? '├' : '└') : next.has(c) ? '│' : ' ')).join('');
    /* the rows of a frame that did not fit: left ends where the names start, escapes and all */
    const bars = Array.from({ length: indent }, (_, c) => (next.has(c) ? '│' : ' ')).join('').trimEnd();

    for(const more of below.splice(0)) lines[more.row] = bars ? more.left + paint(TREE, bars) : more.left.trimEnd();

    lines[row] = lines[row].slice(0, left.length) + (art.trim() ? paint(TREE, art) : art) + lines[row].slice(left.length + indent);

    for(const c of next) if(c > (node ? x : indent)) next.delete(c);
    if(node && x >= 0) next.add(x);
  }

  /* "line:column" and "@offset" in right-aligned columns at LOC_COLUMN, later behind a longer text */
  const widest = list => list.reduce((w, x) => Math.max(w, x), 0);
  /* what a row has before its text: offset, 2, the bytes, 2 */
  const before = width + 2 + 31 + 2;
  const widths = [0, 1].map(i => widest(tails.map(t => t.tail[i][0].length)));

  for(const { row, width: length, tail } of tails)
    lines[row] += ' '.repeat(Math.max(0, LOC_COLUMN - 2 - before - length)) + tail.map(([t, c], i) => ' ' + ' '.repeat(widths[i] - t.length) + (DECIMAL.test(t) ? number(t) : paint(c, t))).join('');

  return lines.join('\n') + '\n';
}

export { MAGIC, KINDS, isBinary, toBinary, toJSON, dump, print };
