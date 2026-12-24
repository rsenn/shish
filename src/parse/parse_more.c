#include "../parse.h"

/* reads ahead for the next command of a list loop and pushes its first token
 * back for parse_list(). 0 at end of input.
 * ----------------------------------------------------------------------- */
int
parse_more(struct parser* p) {
  /* a pushed back T_EOF stays: a terminal must not be read again after it */
  if(p->tok != T_EOF)
    p->pushback = 0;

  p->failed = 0;

  if(parse_gettok(p, P_DEFAULT) & T_EOF)
    return 0;

  p->pushback++;
  return 1;
}
