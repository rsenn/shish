#include "../prompt.h"
#include "../term.h"

/* draw the prompt and the line being edited again on the current row
 *
 *   prompt$ ls -l|        erase the row, print prompt and line, cursor back to term_pos
 *
 * a line wider than the terminal is wrapped over several rows and left to the
 * terminal, which reflows it itself.
 * ----------------------------------------------------------------------- */
void
term_redraw(void) {
  size_t width = term_cmdline.len + (prompt_number == 1 ? prompt_expansion.len : 2);

#ifdef HAVE_WINSIZE
  if(term_size.ws_col && width >= term_size.ws_col)
    return;
#endif

  term_erase();
  prompt_number--;
  prompt_show();
  buffer_putsa(term_output, &term_cmdline);

  if(term_cmdline.len > term_pos)
    term_escape(term_output, term_cmdline.len - term_pos, 'D');

  buffer_flush(term_output);
}
