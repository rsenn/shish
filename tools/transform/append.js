/* transform/append.js - turns "name+=word" into "name=${name}word"
 *
 * appendToAssign(tree) returns a tree that a POSIX shell can run. No file or
 * process I/O.
 */

import { visit } from '../ast/visitor.js';

const APPEND = /^([A-Za-z_]\w*)\+=/;
/* quoted, or written with a backslash */
const S_QUOTED = 0x8003;

const str = (stra, flag = '0x0') => ({ kind: 'string', flag, stra });
const param = (name, flag, braces) => ({ kind: 'parameter_expansion', flag, name, word: null, braces });

/* "x+=~/a" expands the "~", "x=${x}~/a" does not, so it becomes $HOME */
function tilde(parts) {
  const [first, ...rest] = parts;

  if(first?.kind != 'string' || Number(first.flag ?? 0) & S_QUOTED || !first.stra.startsWith('~')) return parts;
  if(!/^~(\/|:|$)/.test(first.stra) || (first.stra == '~' && rest.length)) throw new Error(`cannot rewrite '+=${first.stra}'`);

  return [param('HOME', '0x0', 1), str(first.stra.slice(1)), ...rest];
}

/* one assignment: the word "x+=a$b" as the word "x=${x}a$b" */
function assignment(node) {
  const [first, ...rest] = node.kind == 'word' ? node.list : [node];
  const m = first?.kind == 'string' && APPEND.exec(first.stra);

  if(!m) return node;

  const tail = first.stra.slice(m[0].length);
  const value = tilde(tail ? [{ ...first, stra: tail }, ...rest] : rest);

  return { kind: 'word', list: [{ ...first, stra: `${m[1]}=` }, param(m[1], '0x0', 1), ...value] };
}

const visitor = {
  simple_command: n => (n.vars ? { ...n, vars: n.vars.map(assignment) } : n),
};

const appendToAssign = tree => visit(tree, visitor);

export { appendToAssign };
