#include "../term.h"

/* Ctrl-u in insert mode: delete everything before the cursor
 * ----------------------------------------------------------------------- */
void
term_killline(void) {
  while(term_pos)
    term_backspace();
}
