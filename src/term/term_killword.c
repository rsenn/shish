#include "../term.h"

/* Ctrl-w in insert mode: delete the blanks, then the word, before the cursor
 * ----------------------------------------------------------------------- */
void
term_killword(void) {
  while(term_pos && (term_cmdline.s[term_pos - 1] == ' ' || term_cmdline.s[term_pos - 1] == '\t'))
    term_backspace();

  while(term_pos && term_cmdline.s[term_pos - 1] != ' ' && term_cmdline.s[term_pos - 1] != '\t')
    term_backspace();
}
