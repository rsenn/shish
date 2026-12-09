#include "../harness.h"

#ifdef AST_HARNESS
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../../lib/str.h"

#include <unistd.h>

/* --json-mode: no notes of the harness itself on stderr */
int ast_json_mode;

/* wait for one line on the control channel (raw read(2): a buffered one would
 * swallow stdin that belongs to the script). 1 for "y", else 0, EOF included.
 * ----------------------------------------------------------------------- */
static int
approved(void) {
  char c, first = 0;

  while(read(STDIN_FILENO, &c, 1) == 1) {
    if(c == '\n')
      break;
    if(!first)
      first = c;
  }

  return first == 'y';
}

/* "--ast-harness -c SCRIPT": parse, run the default visitors and, when they
 * blocked something, print
 *
 *   \x1e{"harness":"confirm","ast":[..],"blocked":[".."],"script":".."}
 *
 * and wait for y/n; then run the (transformed) script
 * ----------------------------------------------------------------------- */
void
sh_harness_run(void) {
  union node* list = sh_parse();
  stralloc reasons, text;
  int blocked;

  stralloc_init(&reasons);
  stralloc_init(&text);
  blocked = sh_harness_scan(list, &reasons);

  if(blocked) {
    sh_format(list, &text);

    buffer_putc(fd_out->w, 0x1e);
    sh_harness_json(fd_out->w, list, &reasons, &text);
    buffer_putc(fd_out->w, '\n');
    buffer_flush(fd_out->w);

    if(!approved()) {
      if(!ast_json_mode) {
        buffer_puts(fd_err->w, "ast-harness: not run, rejected\n");
        buffer_flush(fd_err->w);
      }
      sh->exitcode = 1;
      return;
    }
  }

  if(list) {
    struct eval e;

    eval_push(&e, E_JCTL);
    eval_tree(&e, list, E_ROOT | E_LIST);
    sh->exitcode = eval_pop(&e);
  }
}
#endif
