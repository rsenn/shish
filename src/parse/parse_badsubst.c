#include "../fd.h"
#include "../fdtable.h"
#include "../parse.h"
#include "../sh.h"

/* "${" followed by an operator the shell does not have
 * ----------------------------------------------------------------------- */
void
parse_badsubst(struct parser* p) {
  if(parse_aborted)
    return;

  p->failed = 1;
  sh_msg("bad substitution");
  buffer_putnlflush(fd_err->w);
  parse_fail(p, 0);
}
