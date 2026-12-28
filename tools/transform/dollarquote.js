/* transform/dollarquote.js - writes control characters as "$(printf ...)"
 *
 * The parser decodes $'a\tb' into a quoted string holding a raw tab. That is
 * valid POSIX.1-2017 but unreadable and fragile, so dollarQuoteToPrintf(tree)
 * spells it out: "$(printf 'a\tb')". No file or process I/O.
 */

import { visit } from '../ast/visitor.js';

const DQUOTED = 0x01, SQUOTED = 0x02, S_ARITH = 0x20000, S_HEREDOC = 0x80000;
/* any control character but tab and newline, or a tab in a one-line string */
const CONTROL = /[\x01-\x08\x0b-\x1f\x7f]/;
const NAMES = { '\x07': '\\a', '\b': '\\b', '\t': '\\t', '\n': '\\n', '\v': '\\v', '\f': '\\f', '\r': '\\r' };

/* the text as a printf format, "-" would be taken for an option */
const format = s =>
  s
    .replace(/\\/g, '\\\\')
    .replace(/%/g, '%%')
    .replace(/[\x01-\x1f\x7f]/g, c => NAMES[c] ?? '\\' + c.charCodeAt(0).toString(8).padStart(3, '0'))
    .replace(/^-/, '\\055');

/* one part of a word, as the parts that replace it */
function rewrite(part) {
  const flag = Number(part.flag ?? 0);

  if(part.kind != 'string' || !(flag & (DQUOTED | SQUOTED)) || flag & (S_ARITH | S_HEREDOC)) return [part];

  const text = part.stra.replace(/\\(.)/gs, '$1');

  if(!CONTROL.test(text) && !(text.includes('\t') && !text.includes('\n'))) return [part];

  /* "$()" drops trailing newlines, they stay a string */
  const [, body, tail] = /^(.*?)(\n*)$/s.exec(text);
  /* a quoted string is stored with its backslashes doubled */
  const stra = format(body).replace(/\\/g, '\\\\');
  const word = (stra, flag) => ({ kind: 'word', list: [{ kind: 'string', flag, stra }] });
  const subst = {
    kind: 'command_substitution',
    flag: '0x1',
    list: [{ kind: 'simple_command', bgnd: 0, args: [word('printf', '0x0'), word(stra, '0x2')] }],
  };

  return tail ? [subst, { ...part, stra: tail }] : [subst];
}

const visitor = {
  word: n => ({ ...n, list: n.list.flatMap(rewrite) }),
};

const dollarQuoteToPrintf = tree => visit(tree, visitor);

export { dollarQuoteToPrintf };
