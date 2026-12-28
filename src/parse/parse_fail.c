#include "../parse.h"
#include "../sh.h"
#include "../source.h"
#include <stdlib.h>

/* a syntax error whose message is printed: give up
 *
 * POSIX: a non-interactive shell exits on a syntax error.
 *   sh_interactive      the session decides, not the source type
 *   parse_exit_hook     may return: the parser then unwinds with NULL
 *                       (unset in shformat/shparse: exit(1))
 * ----------------------------------------------------------------------- */
void
parse_fail(struct parser* p, enum tok_flag toks) {
  if(!sh_interactive) {
    if(!parse_exit_hook)
      exit(1);

    parse_errtok = p->tok;
    parse_errexp = toks;
    parse_errline = source->position.line;
    parse_errcol = source->position.column;
    parse_exit_hook(1);
    parse_aborted = 1;
  }
}
