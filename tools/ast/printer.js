/* ast/printer.js - a shish AST (the JSON tree) back to shell source
 *
 * Exports print(tree, hooks) and layout(hooks), the hooks that keep the
 * positions of the script. No file or process I/O, so it runs in a browser too.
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
const VSUBST = ['-', '=', '?', '+', '%', '%%', '#', '##', ':', '/', '//', '/#', '/%'];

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

      /* $'a\'b' is stored as a single-quoted a'b */
      if(table == 2) return out(s.replace(/\\(.)/gs, '$1').replace(/'/g, "'\\''"));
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
      /* "<<<word", a here-string */
      if(f & 0x200) op += '<<';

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

      const target = word(list(n.word), depth);

      /* "< <(cmd)" and "> >(cmd)" need their blank */
      return x(op) + (/^[<>]\(/.test(plain(target)) ? ' ' : '') + target;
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

        /* "offset:length" and "pattern/replacement" are two words; anything else one */
        const outer = dqword;

        dqword = (f & 3) == 1 && !(op >= 0x0400 && op <= 0x0700) && op < 0x0900;
        braced++;
        out += op >= 0x0800 ? words(w, depth, x(op == 0x0800 ? ':' : '/')) : word(w, depth);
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

      /* "<(list)" and ">(list)" are flagged command substitutions */
      const sigil = flagsOf(n) & 0x200000 ? '<' : flagsOf(n) & 0x400000 ? '>' : '$';

      return bq ? x('`') + inner + x('`') : x(sigil + (plain(inner).startsWith('(') ? '( ' : '(')) + inner + x(')');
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

      return words(n.pats, depth, operator('|', n)) + operator(')', n) + (cmds.length ? line(depth + 1) + block(cmds, depth + 1) : '') + line(depth + 1) + operator(n.fallthru ? ';&' : ';;', n);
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

/* a token in the output: private-use characters around it and its number */
const MARK = /\uE000\d+\uE001|\uE002/g, PIECE = /\uE000(\d+)\uE001([^\uE002]*)\uE002/g;
/* after these a line break may stand on its own, and needs no ";" to go */
const OPEN = /([;&|({]|^then|^do|^else)$/;
/* the words that close a construct, or divide one, and line up with its start */
const START = /^(if|for|while|until|case|\{|\()$/, END = /^(fi|done|esac|\}|\))$/, MIDDLE = /^(then|do|else|elif)$/;

/* hooks for print() that write the script's own white space again, from the
 * "loc" of the nodes. The printer's indentation and line breaks do not apply:
 * a word goes to its line and column, the rest stays behind the word before.
 * Other hooks (colours, say) are passed in and kept */
function layout(hooks = {}) {
  const tokens = [];
  const style = hooks.token ?? (t => t);
  const wrap = (shown, info) => `\uE000${tokens.push(info) - 1}\uE001${shown}\uE002`;

  /* the position a token stands for: the text of a string, the name of the rest */
  const anchor = ({ role, node }) => {
    const named = role == 'comment' || (role == 'name' && /^(parameter_expansion|for_clause|function_definition)$/.test(node.kind));
    const m = (named || (role == 'string' && node.kind == 'string')) && /(\d+):(\d+)$/.exec(node.loc ?? '');

    return m && +m[1] > 0 ? [+m[1], +m[2]] : null;
  };

  /* a keyword or bracket of the syntax, not a word of the script */
  const syntax = (t, re) => (t.role == 'keyword' || t.role == 'operator') && re.test(t.text);

  /* a "{", "then" or "|" of the syntax, after which a line may break; a word of
   * the script that reads the same does not */
  const opens = t => t.role != 'string' && t.role != 'name' && OPEN.test(t.text);

  /* what takes the place of a line break of the printer */
  const join = (prev, next) => {
    if(!prev) return '';
    if(next.role == 'comment') return ' ';
    if((opens(prev) && prev.text.endsWith('(')) || (next.role == 'operator' && next.text == ')')) return '';
    if(opens(prev) || (next.role == 'operator' && /^(;;|;&|\))$/.test(next.text))) return ' ';
    if(prev.node?.kind == 'case_item' && prev.text == ')') return ' ';
    if(prev.node?.kind == 'case_clause' && prev.text == 'in') return ' ';

    return '; ';
  };

  const finish = out => {
    const items = [];
    let gap = '', at = 0;

    for(const m of out.matchAll(PIECE)) {
      items.push({ gap: gap + out.slice(at, m.index), shown: m[2], ...tokens[+m[1]] });
      at = m.index + m[0].length;
    }

    /* no line breaks but those a here-document needs */
    items.forEach((t, i) => {
      const prev = items[i - 1];

      /* the line break after a comment stays */
      t.breaks = t.gap.includes('\n') && t.role != 'heredoc' && prev?.role != 'heredoc' && prev?.role != 'comment';
      if(t.breaks) t.gap = join(prev, t);
    });

    items.forEach((t, i) => {
      if(t.role == 'operator' && t.text == ';' && items[i + 1]?.role == 'comment') t.shown = t.text = '';
    });

    /* the tokens between a "<<" and its body: a new line there would start the body */
    const pending = new Set();

    items.reduce((waiting, t) => {
      if(waiting) pending.add(t);
      if(t.role == 'heredoc') return 0;

      return waiting + (t.role == 'redirect' && /(?<!<)<<-?$/.test(t.text) ? 1 : 0);
    }, 0);

    let text = '', line = 1, column = 1, indent = 0, last = [1, 0], done = 0;
    const open = []; /* the constructs not yet closed: line and indentation */

    /* writes the tokens, lining up the closing words that start a line */
    const emit = list => {
      for(const t of list) {
        const starts = t.gap.includes('\n') || !text || text.endsWith('\n');
        const from = syntax(t, END) || syntax(t, MIDDLE) ? open[open.length - 1] : null;

        if(starts && !t.placed && from) t.gap = t.gap.replace(/[ \t]*$/, ' '.repeat(from.indent));
        if(starts && !t.placed && /^;[;&]$/.test(t.text)) t.gap = t.gap.replace(/[ \t]*$/, ' '.repeat(indent));

        const rows = (t.gap + t.text).split('\n');

        if(starts) indent = /^ */.exec((t.gap + t.text).split('\n').filter((r, i) => i == t.gap.split('\n').length - 1)[0])[0].length;

        text += t.gap + t.shown;
        line += rows.length - 1;
        column = rows.length > 1 ? rows[rows.length - 1].length + 1 : column + rows[0].length;

        if(syntax(t, START)) open.push({ line, indent });
        else if(syntax(t, END) && !(t.text == ')' && t.node.kind != 'subshell')) open.pop();
      }
    };

    for(let i = 0; i < items.length; i++) {
      const pos = anchor(items[i]);

      /* positions go forward; those in backquotes start over and are skipped */
      if(!pos || pos[0] < last[0] || (pos[0] == last[0] && pos[1] < last[1])) continue;

      const segment = items.slice(done, i + 1);
      const inside = segment.slice(0, -1).reduce((n, t) => n + t.text.split('\n').length - 1, 0);
      const extra = pos[0] - line - inside;

      if(extra > 0) {
        /* one line to each place the printer breaks at: the one that starts this
         * command first, then closing words, then the rest; after an opening word last */
        const rank = (t, i, all) => {
          const prev = items[items.indexOf(t) - 1];

          if(syntax(t, START) || (t.role == 'keyword' && t.text == 'in')) return 4;
          if(prev && opens(prev)) return 0;

          return i == all.length - 1 ? 3 : syntax(t, END) || /^;[;&]$/.test(t.text) ? 2 : 1;
        };
        const breakable = segment.filter(t => t.breaks && !pending.has(t));

        /* "; then" and "; do" may have been two lines */
        for(let k = 0; breakable.length < extra && k + 1 < segment.length; k++) {
          const t = segment[k];

          if(t.role == 'keyword' && t.text == 'in' && !t.breaks) breakable.push(t);

          if(t.role == 'operator' && t.text == ';' && !pending.has(t) && /^(then|do)$/.test(segment[k + 1].text)) {
            t.shown = t.text = '';
            breakable.push(segment[k + 1]);
          }
        }

        const places = breakable
          .sort((a, b) => segment.indexOf(a) - segment.indexOf(b))
          .map((t, i, all) => [t, rank(t, i, all), segment.indexOf(t)])
          .sort((a, b) => b[1] - a[1] || b[2] - a[2])
          .slice(0, extra)
          .sort((a, b) => a[2] - b[2])
          .map(x => x[0]);

        /* blank lines go in front of a command, not inside what was just opened */
        let blank = places.length - 1;

        while(blank > 0 && /([({|]|&&|^then|^do|^else)$/.test(items[items.indexOf(places[blank]) - 1]?.text)) blank--;

        places.forEach((t, k) => (t.gap = '\n'.repeat(k == blank ? extra - places.length + 1 : 1)));

        if(!places.length) {
          let k = segment.length - 1;

          while(k > 0 && !segment[k].gap) k--;

          const t = segment[k], prev = items[done + k - 1];

          /* only between words, and never in front of a here-document body */
          if(t.role != 'heredoc' && (t.gap || !prev || prev.role == 'heredoc')) {
            /* inside a command only a backslash can end a line */
            const bare = !prev || prev.role == 'comment' || prev.role == 'heredoc' || (opens(prev) && !pending.has(t));

            t.gap = bare ? t.gap.trimEnd() + '\n'.repeat(extra) : ' \\\n' + '\\\n'.repeat(extra - 1);
          }
        }
      }

      /* the word the anchor is in starts at the last gap before it */
      let word = segment.length - 1;

      while(word > 0 && !segment[word].gap) word--;

      const prefix = segment.slice(word, -1).map(t => t.text).join('');
      const target = items[i].node.kind == 'string' && /^["']*$/.test(prefix) ? pos[1] : pos[1] - prefix.length;
      /* the column: indent the line the word is on, or widen the gap before it */
      let start = word;

      while(start > 0 && !segment[start].gap.includes('\n') && items[done + start - 1].role != 'heredoc') start--;

      const fresh = segment[start].gap.includes('\n') || !(done + start) || items[done + start - 1]?.role == 'heredoc';

      if(fresh && segment[start].role != 'heredoc') {
        const before = segment.slice(start, word).reduce((n, t, k) => n + t.text.length + (k ? t.gap.length : 0), 0) + (start < word ? segment[word].gap.length : 0);

        segment[start].gap = segment[start].gap.replace(/[ \t]*$/, ' '.repeat(Math.max(0, target - 1 - before)));
        segment[start].placed = true;
      }

      emit(segment.slice(0, word));

      const t = segment[word];

      if(!(fresh && start == word) && /^ +$/.test(t.gap)) t.gap = ' '.repeat(Math.max(1, target - column));

      emit(segment.slice(word));
      done = i + 1;
      last = pos;
    }

    /* after the last position: a construct over several lines closes on one of its own */
    for(const t of items.slice(done)) {
      if(t.breaks && syntax(t, END) && open.length && open[open.length - 1].line < line) t.gap = '\n';

      emit([t]);
    }

    return text + out.slice(at);
  };

  return {
    ...hooks,
    indent: '',
    newline: () => '\n',
    token(text, role, node) {
      /* blanks of a string are its own, those of the rest are white space */
      if(role == 'string') return wrap(style(text, role, node), { text, role, node });

      const [, before, core, after] = /^(\s*)([^]*?)(\s*)$/.exec(text);

      return before + (core && wrap(style(core, role, node), { text: core, role, node })) + after;
    },
    heredoc(body) {
      const bare = body.replace(MARK, '');

      return wrap(bare, { text: bare, role: 'heredoc', node: null });
    },
    plain: text => text.replace(MARK, ''),
    finish,
  };
}

export { print, layout };
