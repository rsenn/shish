/* shast-lib.js - the dump of a shish binary AST
 *
 * dump(bytes, opts) lists offset, bytes and meaning of every frame. Pure
 * functions: no fs, no process, so it runs on qjsm, node, bun, deno and in a
 * browser. The reader and writer are in ast/binary.js, the command line is
 * shast.js.
 */

import { print } from './ast/printer.js';
import { MAGIC, INLINE_VERSION, STREAM_VERSION, chunks, isBinary, KINDS, NODE_NAMES, F_HAS_LOC, KINDS_SPAN, SCHEMA, unzigzag, dec, COMMENT, toJSON } from './ast/binary.js';

const SEXTANTS=[ 0x20, 0x1fb00, 0x1fb03, 0x1fb04, 0x1fb0f, 0x1fb10, 0x1fb13, 0x258c, 0x1fb01, 0x1fb02, 0x1fb05, 0x1fb06, 0x1fb11, 0x1fb12, 0x1fb14, 0x1fb15, 0x1fb07, 0x1fb08, 0x1fb0b, 0x1fb0c, 0x1fb16, 0x1fb17, 0x1fb1a, 0x1fb1b, 0x1fb09, 0x1fb0a, 0x1fb0d, 0x1fb0e, 0x1fb18, 0x1fb19, 0x1fb1c, 0x1fb1d, 0x1fb1e, 0x1fb1f, 0x1fb22, 0x1fb23, 0x1fb2e, 0x1fb2f, 0x1fb32, 0x1fb33, 0x1fb20, 0x1fb21, 0x1fb24, 0x1fb25, 0x1fb30, 0x1fb31, 0x1fb34, 0x1fb35, 0x1fb26, 0x1fb27, 0x1fb2a, 0x1fb2b, 0x1fb36, 0x1fb37, 0x1fb3a, 0x1fb3b, 0x1fb28, 0x1fb29, 0x1fb2c, 0x1fb2d, 0x1fb38, 0x1fb39, 0x1fb3c, 0x2588 ].map(n => String.fromCodePoint(n));

/* ---- dump ------------------------------------------------------------- */

const FLAG_NAMES = ['has_loc', 'has_name', 'has_word', 'wrap', 'has_varn', 'has_in', 'bgnd', 'posix', 'has_fallthru'];
/* the same without opts.keys, as "name,loc" */
const FLAG_SHORT = ['loc', 'name', 'word', 'wrap', 'varn', 'in', 'bgnd', 'posix', 'fallthru'];
const SHORT_ORDER = ['word', 'wrap', 'name', 'varn', 'loc', 'in', 'posix', 'bgnd', 'fallthru'];

/* the kind column of a record, as wide as the longest name */
const KIND_WIDTH = Math.max(...KINDS.map(k => k.length));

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
const COUNT = xterm(128);
/* a list count in the id column */
const records = v => `${v} record${v == 1 ? ' follows' : 's follow'}`;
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
/* a colour escape, and the same or one character */
const COLOR = /\x1b\[[\d;]*m/g, PIECE = /\x1b\[[\d;]*m|[^]/g;
/* the longest shell text of a word part */
const SOURCE_WIDTH = 60;

/* names of the .flag bits: R_* (src/redir.h) and S_* (src/expand.h) */
const R_NAMES = ['IN', 'OUT', 'OPEN', 'DUP', 'HERE', 'STRIP', 'APPEND', 'CLOBBER', 'NOW'];
const S_TABLE = ['', 'DQUOTED', 'SQUOTED', 'EXPR'];
const S_SPECIAL = ['', 'ARGC', 'ARGV', 'ARGVS', 'EXITCODE', 'FLAGS', 'BGEXCODE', 'ARG', 'PID'];
const S_VAR = ['', 'ASGNDEF', 'ERRNULL', 'ALTERNAT', 'RSSFX', 'RLSFX', 'RSPFX', 'RLPFX', 'RANGE', 'REPLACE', 'REPLACEALL', 'REPLPFX', 'REPLSFX'];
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
/* the N_ARG* nodes, shown as shell text */
const ARGS = new Set([...WORDY].filter(k => k != 'assignment'));
/* an objdump-like listing: offset from the start of the blob, the bytes of
 * one frame (the magic, the root field, the atom table, then each list
 * count and node record), and what the frame means. A list is shown as the
 * union node member holding it (.cmds[2]), a reference as @offset of one.
 *
 *   opts.keys   every value as key=value, lists as .member[n] not "(n)"
 *   opts.flags  the flags of each record, "name,loc"
 *   opts.numberBranches  "─1─" before each of several items of a list
 *   opts.nodeNames  N_SIMPLECMD (enum kind) for simple_command; 'column' keeps
 *                   the names and puts the enum name in a column of its own
 *   otherwise   .flag bits by name, strings bare, "line:column @offset"
 *   opts.color  the bytes of a field and its text get the same colour */
function dump(bytes, opts = {}) {
  /* a stream: its magic, then each chunk listed as a blob of its own, with offsets from its start */
  if(isBinary(bytes) && bytes[MAGIC.length - 1] == STREAM_VERSION) {
    const rows = [`${'0000'.padEnd(6)}${'000 101 123 124 004'.padEnd(33)}stream magic`];

    chunks(bytes).forEach(([from, to], i) => {
      rows.push('', `chunk #${i}  ${to - from} bytes at offset ${from}`, dump(bytes.subarray(from, to), opts).trimEnd());
    });

    return rows.join('\n') + '\n';
  }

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
  const idWidth = opts.nodeNames == 'column' ? Math.max(records(9999).length, ...NODE_NAMES.map(n => n.length)) : 0;
  /* what a row has before its text: offset, 2, the bytes, 2, the id column */
  const before = width + 2 + 31 + 2 + (idWidth ? idWidth + 2 : 0);
  let p = 0;

  /* a frame is a list of [text, color, from, to]: the text of one field,
   * its colour and the bytes it was read from. Bytes go 8 to a row, the
   * text on the first row */
  const number = v => {
    const [line, column] = v.split(':');

    return column === undefined ? paint(NUMBER, v) : `${paint(LINE, line)}:${paint(COLUMN, column)}`;
  };
  /* lines that end in a position: row -> the columns it has */
  const tails = new Map();
  /* rows with a name: row, where the name starts, nesting, is it a node record */
  const names = [];
  /* byte index -> of a string's length (1) or one of its characters (0) */
  const literal = new Map();
  /* the length at from..at, the characters at at..to */
  const mark = (from, at, to) => {
    for(let i = from; i < to; i++) literal.set(i, i < at ? 1 : 0);
  };
  /* head: { end }, where a record's first number ends; id: [name, colour] */
  const frame = (from, parts, head, tree, id) => {
    const col = [], tail = [];

    for(const [, c, f, t] of parts) for(let i = f; i < t; i++) col[i] = c;

    /* 6th element: not part of the text */
    tail.push(...parts.filter(x => x[5]));
    parts = parts.filter(x => !x[5] && x[0] !== '');
    /* a string gives way, so that no line runs past the positions */
    let over = parts.map(x => x[0]).join(' ').length - (LOC_COLUMN - 2 - before);

    for(const part of parts)
      part[0] = part[0].replace(QUOTED, q => {
        const cut = Math.min(over + 3, q.length - 8);

        if(over <= 0 || cut <= 3) return q;

        over -= cut - 3;
        return `${q.slice(0, -1 - cut)}..."`;
      });

    /* each position on the row its bytes start in */
    tail.forEach((part, i) => {
      const row = lines.length + Math.floor((part[2] - from) / 8);

      if(!tails.has(row)) tails.set(row, []);
      tails.get(row)[i] = part;
    });

    /* key=value: only the key is coloured */
    const text = parts
      .map(([t, c, , , whole]) => {
        /* 0: a node or member name stays plain, its bytes are coloured */
        /* a string: painted already */
        if(typeof whole == 'string') return whole;
        /* -1: the name of a record, not its indentation */
        if(whole === -1) return t.replace(/^( *)(─\d+─)?(\S+)/, (m, space, tag = '', name) => space + tag + paint(c, name));
        if(whole === 0) return t.replace(/^( *)([.(].*)$/, (m, space, label) => space + paint(c, label));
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

      /* the offset where a frame starts, not on a count nobody refers to */
      const [name, color] = (o == from && id) || ['', ''];
      const column = idWidth ? paint(color, name) + ' '.repeat(idWidth - name.length + 2) : '';
      const left = `${o == from && !tree?.unnumbered ? paint(OFFSET, offset(o)) : ' '.repeat(width)}  ${row}${pad}  ${column}`;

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

  /* a word part as shell text, plain and coloured: quotes and "${}" like the
   * flags byte, names and strings like the characters of the atoms */
  const source = (node, max) => {
    const colors = { quote: hue(1), expansion: hue(1), operator: hue(1), redirect: hue(1), keyword: COMMAND, number: NUMBER };
    const escape = t => t.replace(/[\x00-\x1a\x1c-\x1f\x7f]/g, c => JSON.stringify(c).slice(1, -1));
    const token = (t, role) => paint(colors[role] ?? STRING, escape(t));
    /* a here-document brings line breaks of its own */
    let painted = print([{ kind: 'word', list: [node] }], { token, newline: () => '; ', indent: '' }).replace(/\n/g, '\\n');
    let text = painted.replace(COLOR, '');

    if(!text) (text = '""'), (painted = paint(hue(1), text));

    if(text.length > max) {
      let room = max - 3;

      painted = painted.replace(PIECE, c => (c.length > 1 ? c : room-- > 0 ? c : '')) + paint(STRING, '...');
      text = text.slice(0, max - 3) + '...';
    }

    return [text, painted];
  };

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

    /* with an id column a count goes there, and the tree runs on to the items */
    const moved = idWidth && text[0] == '(';
    const color = text[0] == '(' ? COUNT : MEMBER_LABEL;

    frame(at, [[moved ? '' : ' '.repeat(indent) + text, color, at, p, 0]], undefined, { indent, node: false, draw: moved ? indent + 2 : indent, unnumbered: text[0] == '(' && (member === null || !labels.has(at)) }, moved ? [records(v), color] : undefined);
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

    /* a comment: two strings around a position */
    if(head == COMMENT) {
      const string = (key, c) => {
        const at = p, v = read();

        if(inline) mark(at, p, p + v);

        const value = quote(inline ? dec.decode(bytes.subarray(p, (p += v))) : (atoms[v] ?? '?'));

        return [opts.keys ? `${key}=${inline ? '' : `#${v} `}${value}` : value, c, at, p];
      };
      const name = [(' '.repeat(x + 1) + tag + 'comment').padEnd(KIND_WIDTH + 7), DIM, from, idEnd, -1];
      const [shown, ...rest] = string('file', hue(1));
      const file = [opts.keys ? shown : '', ...rest];
      const f = p, line = read(), mid = p, column = read(), at = p, offset = read();
      const stra = string('stra', STRING);
      const bare = !opts.keys;

      frame(
        from,
        [
          name,
          file,
          stra,
          [bare ? `${line}:${column}` : `loc=${line}:${column}`, bare ? '' : hue(2), f, f, bare, bare],
          ['', LINE, f, mid],
          ['', COLUMN, mid, at],
          [bare ? `@${offset}` : `offset=${offset}`, REF, at, stra[2], bare, bare],
        ],
        { end: idEnd },
        { x, indent: x + 1, node: true },
      );
      continue;
    }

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

    const names = FLAG_NAMES.filter((n, i) => flags & (1 << i));
    const short = SHORT_ORDER.filter(n => flags & (1 << FLAG_SHORT.indexOf(n)));
    const out = [[(' '.repeat(x + 1) + tag + (opts.nodeNames === true ? NODE_NAMES[id] : kind)).padEnd(KIND_WIDTH + 7), WORDY.has(kind) ? WORD : COMMAND, from, idEnd, -1]];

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

    if(!opts.keys && ARGS.has(kind)) {
      const room = LOC_COLUMN - 2 - before - out.slice(0, first).map(x => x[0]).join(' ').length - 1;
      const [text, painted] = source(toJSON(bytes, from), Math.max(8, Math.min(room, SOURCE_WIDTH)));

      /* the fields keep colouring their bytes, the text stands for them */
      out.slice(first).forEach(part => (part[0] = /=@/.test(part[0]) ? part[0] : ''));
      out.push([text, '', 0, 0, painted]);
    }

    if(flags & F_HAS_LOC) {
      /* the script name, a string field */
      const start = p, v = read(), c0 = hue(n++);

      if(inline) mark(start, p, p + v);

      const file = quote(inline ? dec.decode(bytes.subarray(p, (p += v))) : (atoms[v] ?? '?'));

      out.push(opts.keys ? [`file=${inline ? '' : `#${v} `}${file}`, c0, start, p] : ['', c0, start, p]);

      const f = p, line = read(), mid = p, column = read(), c = hue(n++), at = p, offset = read();
      const bare = !opts.keys;

      out.push([bare ? `${line}:${column}` : `loc=${line}:${column}`, bare ? '' : c, f, f, bare, bare]);
      out.push(['', LINE, f, mid]);
      out.push(['', COLUMN, mid, at]);
      n++;
      out.push([bare ? `@${offset}` : `offset=${offset}`, REF, at, p, bare, bare]);
      n++;
    }

    frame(from, out, { end: idEnd }, { x, indent: x + 1, node: true }, [NODE_NAMES[id], WORDY.has(kind) ? WORD : COMMAND]);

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
    const { row, left, x, indent, node, more, draw = indent } = names[i];

    if(more) {
      below.push(names[i]);
      continue;
    }

    const art = Array.from({ length: draw }, (_, c) => (node && c == x ? (next.has(c) ? '├' : '└') : next.has(c) ? '│' : ' ')).join('');
    /* the rows of a frame that did not fit: left ends where the names start, escapes and all */
    const bars = Array.from({ length: indent }, (_, c) => (next.has(c) ? '│' : ' ')).join('').trimEnd();

    for(const more of below.splice(0)) lines[more.row] = bars ? more.left + paint(TREE, bars) : more.left.trimEnd();

    const line = lines[row].padEnd(left.length);

    lines[row] = (line.slice(0, left.length) + (art.trim() ? paint(TREE, art) : art) + line.slice(left.length + draw)).trimEnd();

    for(const c of next) if(c > (node ? x : indent)) next.delete(c);
    if(node && x >= 0) next.add(x);
  }

  /* "line:column" and "@offset" in right-aligned columns at LOC_COLUMN, later behind a longer text */
  const widest = list => list.reduce((w, x) => Math.max(w, x), 0);
  const widths = [0, 1].map(i => widest([...tails.values()].map(t => t[i]?.[0].length ?? 0)));

  for(const [row, tail] of tails) {
    const pad = ' '.repeat(Math.max(0, LOC_COLUMN - 2 - lines[row].replace(COLOR, '').length));
    const cells = widths.map((w, i) => {
      const [t, c] = tail[i] ?? [''];

      return ' ' + ' '.repeat(w - t.length) + (DECIMAL.test(t) ? number(t) : paint(c, t));
    });

    lines[row] = (lines[row] + pad + cells.join('')).trimEnd();
  }

  return lines.join('\n') + '\n';
}

export { dump };
