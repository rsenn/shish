#include "../fd.h"
#include "../fdtable.h"
#include "../parse.h"
#include "../sh.h"
#include "../source.h"
#include "../tree.h"
#include <stdlib.h>

/* parse error message
 * ----------------------------------------------------------------------- */
void*
parse_error(struct parser* p, enum tok_flag toks) {
  if(p->tok && !parse_aborted) {
    p->failed = 1;
    sh_msg("unexpected token ");

    buffer_puts(fd_err->w, parse_tokname(p->tok, 0));

    if(toks > 0) {
      buffer_puts(fd_err->w, ", expecting '");
      buffer_puts(fd_err->w, parse_tokname(toks, 1));
      buffer_puts(fd_err->w, "'");
    }

    buffer_putnlflush(fd_err->w);

    /* POSIX: a non-interactive shell exits on a syntax error.
     *   sh_interactive      the session decides, not the source type
     *   parse_exit_hook     may return: the parser then unwinds with NULL
     *                       (unset in shformat/shparse: exit(1)) */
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

  return NULL;
}
