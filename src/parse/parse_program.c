#include "../parse.h"
#include "../source.h"
#include "../tree.h"
#include "../../lib/stralloc.h"

/* parse the current source to EOF into one chain of lists
 * ----------------------------------------------------------------------- */
union node*
parse_program(void) {
  struct parser p;
  union node *script = 0, **nptr = &script;

  parse_init(&p, P_DEFAULT);

  while(parse_more(&p)) {
    size_t start = p.tokstart.offset;
    union node* list;

    parse_lineno = source->position.line;

    if((list = parse_list(&p)) && parse_list_item_hook)
      parse_list_item_hook(list, start);

    nptr = tree_append(nptr, list);
    parse_end(&p);
  }

  stralloc_free(&p.sa);
  return script;
}
