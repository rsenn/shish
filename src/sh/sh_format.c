#include "../harness.h"

#ifdef AST_HARNESS

/* canonical text of a tree, the way shformat prints it
 * ----------------------------------------------------------------------- */
void
sh_format(union node* list, stralloc* out) {
  if(list)
    tree_cat(list, out);
}
#endif
