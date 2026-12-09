#include "../harness.h"

#ifdef AST_HARNESS
#include "../ast.h"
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
    struct ast a;
    size_t i;

    sh_format(list, &text);

    ast_init(&a, fd_out->w, 0);
    a.loc = 0;
    a.range = 1;
    a.j.minify = 1;

    buffer_putc(fd_out->w, 0x1e);
    json_open(&a.j, '{');
    json_kstr(&a.j, "harness", "confirm");
    json_key(&a.j, "ast");
    ast_list(&a, list);
    json_key(&a.j, "blocked");
    json_open(&a.j, '[');

    for(i = 0; i < reasons.len;) {
      size_t c = str_len(reasons.s + i), r = str_len(reasons.s + i + c + 1);

      json_open(&a.j, '{');
      json_key(&a.j, "command");
      json_str(&a.j, reasons.s + i, c);
      json_key(&a.j, "reason");
      json_str(&a.j, reasons.s + i + c + 1, r);
      json_close(&a.j, '}');
      i += c + r + 2;
    }

    json_close(&a.j, ']');
    json_key(&a.j, "script");
    json_str(&a.j, text.s, text.len);
    json_close(&a.j, '}');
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
