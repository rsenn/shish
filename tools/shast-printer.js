/* shast-printer.js - a shish AST (the JSON tree) back to shell source
 *
 * Exports print(tree, hooks). No file or process I/O, so it runs in a
 * browser too.
 */

/* the tree (the shape toJSON() returns and "shparse" prints) back to shell
 * source, as src/tree/tree_cat.c does, one command a line.
 *
 *   hooks.token(text, role, node)  every piece of the output; role: keyword,
 *                                  operator, redirect, quote, string,
 *                                  expansion, name, number, comment
 *   hooks.node(node, next)         around a node, next() is its default text
 *   hooks.newline(depth)           a line break; hooks.indent: one level
 *   hooks.heredoc(body)            a here-document body with its delimiter
 *   hooks.plain(text)              printed text without the hooks' markup
 *   hooks.finish(text)             the whole output, once */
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
  const plain = hooks.plain ?? (t => t);
  const newline = hooks.newline ?? (depth => '\n' + indent.repeat(depth));
  /* here-document bodies wait until the line they belong to ends */
  let here = [], backquotes = 0, braced = 0;
  /* in a quoted "${a+word}" single quotes and backslashes are literal */
  let dqword = false;

  const flush = () => here.splice(0).join('');
  const line = depth => (here.length ? '\n' + flush() + newline(depth).replace(/^\n/, '') : newline(depth));

  /* a malformed expression ("$((--))") leaves an operand out */
  const node = (n, depth) => (!n ? '' : hooks.node ? hooks.node(n, () => emit(n, depth)) : emit(n, depth));

  /* statements: each on a line of its own, or separated on one line */
  /* not join(): a line break writes the here-documents waiting by then */
  const block = (l, depth) => l.reduce((out, c, i) => out + (i ? line(depth) : '') + node(c, depth) + (c.bgnd ? token(' &', 'operator', c) : ''), '');
  /* a comment takes the rest of its line, so what follows starts a new one */
  const inline = (l, depth) =>
    l
      .map((c, i) => {
        const text = node(c, depth) + (c.bgnd ? token(' &', 'operator', c) : '');

        if(c.kind == 'comment') return text + line(depth);

        return text + (i + 1 < l.length ? (c.bgnd || l[i + 1].kind == 'comment' ? ' ' : token('; ', 'operator', c)) : '');
      })
      .join('');
  /* a list node stands for its statements */
  const list = v => (Array.isArray(v) ? v : v ? [v] : []);
  const statements = v => list(v).flatMap(c => (c.kind == 'list' && !c.rdir && !c.bgnd ? list(c.cmds) : [c]));
  /* a condition and the keyword after it: "&" ends a statement as ";" does */
  const condition = (v, then, depth, n) => {
    const l = statements(v);

    const last = l[l.length - 1];
    const separator = last?.kind == 'comment' ? '' : token(last?.bgnd ? ' ' : '; ', 'operator', n);

    return inline(l, depth) + separator + token(then, 'keyword', n);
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

  const keyword = (t, n) => token(t, 'keyword', n);
  const operator = (t, n) => token(t, 'operator', n);

  const loop = (n, depth) =>
    keyword(n.kind == 'while_clause' ? 'while ' : 'until ', n) + condition(n.test, 'do', depth, n) + body(n.cmds, depth) + keyword('done', n) + redirects(n, depth);
  const logical = (n, depth) => node(n.left, depth) + operator(n.kind == 'and' ? ' && ' : ' || ', n) + node(n.right, depth);
  const parts = (n, depth) => word(list(n.list), depth);

  /* the text of a node, by its kind */
  const printers = {
    comment: n => token(n.stra ?? '', 'comment', n),
    simple_command: (n, depth) => [...list(n.vars), ...list(n.args), ...list(n.rdir)].map(c => node(c, depth)).join(' '),
    word: parts,
    assignment: parts,
    string(n) {
      const table = flagsOf(n) & 3;
      const s = n.stra ?? '';

      const out = t => token(t, 'string', n);

      if(table == 2) return out(s.replace(/\\(.)/gs, '$1'));
      if(table == 1) return out(s.replace(/\\(.)/gs, (m, c) => ('"$`\\'.includes(c) ? m : c)).replace(/(?<!\\)((?:\\\\)*)(["$`])/g, '$1\\$2'));

      /* "\if" is stored as "if" and the flag; a glob keeps its backslashes */
      const escaped = (flagsOf(n) & 0x18000) == 0x8000 && !s.includes('\\') && /^[\w~#{-]/.test(s) && !/^\w+=/.test(s);

      /* what was written as "\(" outside of quotes is stored bare */
      /* between "${" and "}" blanks and operators are literal as they are */
      if(dqword) return out(s.replace(/\\(.)/gs, '$1').replace(/[\\"`$}]/g, '\\$&'));

      return out((escaped ? '\\' + s : s).replace(braced ? /\\.|["'`}]|\$(?=[\w({@*#?!$'"-]|$)/gs : /\\.|["'`;&|<>() \t]|\$(?=[\w({@*#?!$'"-]|$)/gs, m => (m.length > 1 ? m : '\\' + m)));
    },
    redirect(n, depth) {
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

          const lines = text + literal(delim) + '\n';

          here.push(hooks.heredoc?.(lines) ?? lines);
        }

        return x(op) + quoted;
      }

      if(f & 0x80) op += '|';

      return x(op) + word(list(n.word), depth);
    },
    parameter_expansion(n, depth) {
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
        const outer = dqword;

        dqword = (f & 3) == 1 && !(op >= 0x0400 && op <= 0x0700);
        braced++;
        out += op == 0x0800 ? words(w, depth, x(':')) : word(w, depth);
        braced--;
        dqword = outer;
      }

      if(braces) out += x('}');

      return out;
    },
    command_substitution(n, depth) {
      const bq = flagsOf(n) & 0x40000 && !backquotes;

      if(bq) backquotes++;

      const before = here, outer = braced, quoted = dqword;

      here = [];
      braced = 0;
      dqword = false;

      let inner = inline(list(n.list), depth);

      if(here.length) inner += '\n' + flush();
      here = before;
      braced = outer;
      dqword = quoted;
      if(bq) {
        backquotes--;
        /* backquotes take one level of backslashes away */
        inner = inner.replace((flagsOf(n) & 3) == 1 ? /\\(?=[\\$`"])/g : /\\(?=[\\$`])/g, '\\\\').replace(/`/g, '\\`');
      }

      const x = t => token(t, 'expansion', n);

      return bq ? x('`') + inner + x('`') : x(plain(inner).startsWith('(') ? '$( ' : '$(') + inner + x(')');
    },
    arithmetic_expansion: (n, depth) => token('$((', 'expansion', n) + words(n.tree, depth, ', ') + token('))', 'expansion', n),
    number: n => token((n.base == 8 ? '0' : n.base == 16 ? '0x' : '') + n.num.toString(n.base == 8 || n.base == 16 ? n.base : 10), 'number', n),
    paren_expr: (n, depth) => operator('(', n) + words(n.tree, depth, ', ') + operator(')', n),
    conditional_expr: (n, depth) => node(n.cond, depth) + operator(' ? ', n) + node(n.ontrue, depth) + operator(' : ', n) + node(n.onfalse, depth),
    pipeline: (n, depth) => list(n.cmds).map(c => node(c, depth)).join(operator(' | ', n)),
    and: logical,
    or: logical,
    not: (n, depth) => keyword('! ', n) + inline(list(n.cmds), depth),
    time: (n, depth) => keyword(n.posix ? 'time -p ' : 'time ', n) + inline(list(n.cmds), depth),
    list: (n, depth) => inline(list(n.cmds), depth) + redirects(n, depth),
    subshell(n, depth) {
      const cmds = statements(n.cmds);
      const inner = cmds.length == 1 && !cmds[0].bgnd ? node(cmds[0], depth + 1) + (here.length ? line(depth) : '') : body(cmds, depth);

      return operator(plain(inner).startsWith('(') ? '( ' : '(', n) + inner + operator(')', n) + redirects(n, depth);
    },
    brace_group: (n, depth) => keyword('{', n) + body(n.cmds, depth) + keyword('}', n) + redirects(n, depth),
    function_definition: (n, depth) => token(n.name, 'name', n) + operator('() ', n) + list(n.body).map(c => node(c, depth)).join(' '),
    for_clause(n, depth) {
      const args = list(n.args);
      const items = args.length || n.has_in ? ' ' + keyword('in', n) + args.map(a => ' ' + node(a, depth)).join('') : '';

      return keyword('for ', n) + token(n.varn, 'name', n) + items + operator('; ', n) + keyword('do', n) + body(n.cmds, depth) + keyword('done', n) + redirects(n, depth);
    },
    while_clause: loop,
    until_clause: loop,
    if_clause(n, depth) {
      let out = keyword('if ', n) + condition(n.test, 'then', depth, n) + body(n.cmd0, depth);
      let other = list(n.cmd1);

      while(other.length == 1 && other[0].kind == 'if_clause' && !other[0].rdir && !other[0].bgnd) {
        const e = other[0];

        out += keyword('elif ', n) + condition(e.test, 'then', depth, n) + body(e.cmd0, depth);
        other = list(e.cmd1);
      }

      if(other.length) out += keyword('else', n) + body(other, depth);

      return out + keyword('fi', n) + redirects(n, depth);
    },
    case_clause(n, depth) {
      const items = list(n.list)
        .map(i => line(depth + 1) + node(i, depth + 1))
        .join('');
      const subject = word(list(n.word).flatMap(w => (w.kind == 'word' ? list(w.list) : [w])), depth);

      return keyword('case ', n) + subject + ' ' + keyword('in', n) + items + line(depth) + keyword('esac', n) + redirects(n, depth);
    },
    case_item(n, depth) {
      const cmds = statements(n.cmds);

      return words(n.pats, depth, operator('|', n)) + operator(')', n) + (cmds.length ? line(depth + 1) + block(cmds, depth + 1) : '') + line(depth + 1) + operator(';;', n);
    },
  };

  /* the arithmetic operators */
  for(const [kind, op] of Object.entries(ARITH)) printers[kind] = (n, depth) => node(n.left, depth) + operator(` ${op} `, n) + node(n.right, depth);
  for(const [kind, op] of Object.entries(PREFIX))
    printers[kind] = (n, depth) => {
      const x = node(n.node, depth);

      return operator(op, n) + (plain(x)[0] == op.slice(-1) ? ' ' : '') + x;
    };
  for(const [kind, op] of Object.entries(POSTFIX)) printers[kind] = (n, depth) => node(n.node, depth) + operator(op, n);

  const emit = (n, depth) => {
    if(!Object.hasOwn(printers, n.kind)) throw new Error(`cannot print node kind '${n.kind}'`);

    return printers[n.kind](n, depth);
  };

  const roots = list(tree);
  const out = block(roots, 0);

  const all = here.length ? out + '\n' + flush() : out;

  return hooks.finish?.(all) ?? all;
}

export { print };
