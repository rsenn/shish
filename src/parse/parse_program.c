#include "../parse.h"
#include "../source.h"
#include "../tree.h"

/* parse the current source to EOF into one chain of lists
 * ----------------------------------------------------------------------- */
union node*
parse_program(void) {
  struct parser p;
  union node *script = 0, **nptr = &script;

  parse_init(&p, P_DEFAULT);

  for(;;) {
    p.pushback = 0;

    if(parse_gettok(&p, P_DEFAULT) & T_EOF)
      break;

    p.pushback++;
    parse_lineno = source->position.line;
    nptr = tree_append(nptr, parse_list(&p));

    /* a clean T_EOF right after the last command is not an error */
    if(!(p.tok & (T_NL | T_SEMI | T_BGND)) && p.tok != T_EOF)
      parse_error(&p, 0);
  }

  return script;
}
