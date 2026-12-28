/* transform/herestring.js - turns "<<<word" into a here-document
 *
 * herestringToHeredoc(tree) returns a tree that a POSIX shell can run. No file
 * or process I/O.
 */

import { visit } from '../ast/visitor.js';

const R_IN = 0x01, R_HERE = 0x10, R_HERESTR = 0x200;
/* quoting of a string or an expansion, and a here-document body */
const DQUOTED = 0x01, SQUOTED = 0x02, BODY = 0x80000;

/* the first of the pattern operators, "${a%word}" */
const S_PATTERN = 0x0400;
const text = (stra, flag) => ({ kind: 'string', flag: `0x${flag.toString(16)}`, stra });
/* "a\ b" is stored for the text "a b" */
const unescape = s => s.replace(/\\(.)/gs, '$1');

/* a part of the word as it reads in a here-document body: quotes and
 * backslashes are gone, expansions stay as they are, without a position */
const bodyPart = {
  string: n => text(unescape(n.stra ?? ''), BODY | DQUOTED),
  parameter_expansion({ loc, ...n }) {
    const flag = Number(n.flag ?? 0);

    /* quotes are literal in the word of an unquoted "${a-word}" here, so it
     * is turned into the quoted form; a pattern keeps its quotes */
    if(!n.word || flag & 3 || (flag & 0x0f00) >= S_PATTERN) return n;

    return { ...n, flag: `0x${(flag | DQUOTED).toString(16)}`, word: tilde(n.word.flatMap(p => (p.kind == 'word' ? p.list : [p]))).map(operand) };
  },
  command_substitution: n => n,
  arithmetic_expansion: n => n,
};

/* a body has no tilde expansion, so a leading "~" becomes $HOME */
function tilde(parts) {
  const [first, ...rest] = parts;

  if(first?.kind != 'string' || Number(first.flag ?? 0) & 0x8003 || !first.stra?.startsWith('~')) return parts;
  if(first.stra != '~' && !first.stra.startsWith('~/')) throw new Error(`cannot put '${first.stra}' into a here-document`);
  if(first.stra == '~' && rest.length) throw new Error('cannot put a "~" joined to other words into a here-document');

  return [{ kind: 'parameter_expansion', flag: '0x1', name: 'HOME', word: null }, text(first.stra.slice(1), 0), ...rest];
}

/* the parts of a word as the parts of a body */
const body = parts =>
  tilde(parts).map(p => {
    if(!Object.hasOwn(bodyPart, p.kind)) throw new Error(`cannot put a ${p.kind} into a here-document`);

    return bodyPart[p.kind](p);
  });

/* the printer unescapes a quoted operand itself, so the text stays as it is */
const operand = p => (p.kind == 'string' ? text(p.stra ?? '', DQUOTED) : bodyPart[p.kind](p));

/* a delimiter that occurs nowhere in the word, nor in one nested in it */
function delimiter(parts) {
  const seen = JSON.stringify(parts);
  let name = 'EOF';

  for(let i = 1; seen.includes(name); i++) name = `EOF${i}`;

  return name;
}

const visitor = {
  redirect(n) {
    if(!(n.flag & R_HERESTR)) return n;

    const parts = body(n.word.flatMap(p => (p.kind == 'word' ? p.list : [p])));
    const name = delimiter(parts);
    /* text only: quote the delimiter, and nothing in the body needs escapes */
    const literal = parts.every(p => p.kind == 'string');
    const lines = literal
      ? [text(parts.map(p => p.stra).join('') + '\n', BODY | SQUOTED)]
      : [...parts, text('\n', BODY | DQUOTED)];

    return {
      ...n,
      flag: R_IN | R_HERE,
      word: [{ kind: 'word', list: lines }],
      delim: [text(name, literal ? SQUOTED : 0)],
    };
  },
};

const herestringToHeredoc = tree => visit(tree, visitor);

export { herestringToHeredoc };
