#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../parse.h"

/* parse_exit_hook target: a syntax error must unwind back to the
 * current shutil_*() call, not exit(1) the whole WASM runtime
 * (the plain-exit(1) fallback parse_error() would otherwise take) or
 * pull in sh_exit()'s interpreter/trap machinery (see fixes/219).
 * Matches sh_exit()'s own "never returns" contract. */
void
shutil_exit_hook(int code) {
  stralloc msg;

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
  longjmp(shutil_syntax_error, code ? code : -1);
}
#endif
