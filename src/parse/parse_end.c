#include "../parse.h"

/* checks the token that ended a parse_list(): ";", "&", newline or end of
 * input. 0 after reporting anything else as a syntax error.
 * ----------------------------------------------------------------------- */
int
parse_end(struct parser* p) {
  if((p->tok & (T_NL | T_SEMI | T_BGND)) || p->tok == T_EOF)
    return 1;

  parse_error(p, 0);
  return 0;
}
