#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../parse.h"

/* parse_exit_hook target: records the error and returns, so that the parser
 * unwinds with parse_aborted set and pops every fd and source it pushed.
 * ----------------------------------------------------------------------- */
void
shutil_exit_hook(int code) {
  stralloc msg;

  (void)code;
  stralloc_init(&msg);
  stralloc_cats(&msg, "unexpected token ");
  stralloc_cats(&msg, parse_tokname(parse_errtok, 0));

  if(parse_errexp) {
    stralloc_cats(&msg, ", expecting '");
    stralloc_cats(&msg, parse_tokname(parse_errexp, 1));
    stralloc_catc(&msg, '\'');
  }

  shutil_fail_at(msg.s, msg.len, parse_errline, parse_errcol);
  stralloc_free(&msg);
}
#endif
