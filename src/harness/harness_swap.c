#include "../harness.h"

#ifdef HARNESS_MODE
#include "../tree.h"

extern union node* functions;

/* the function list not in use: the harness's, or the script's while inside */
union node* harness_other;
static int harness_inside;

int
harness_swap(int inside) {
  int was = harness_inside;

  if(inside != was) {
    union node* t = functions;

    functions = harness_other;
    harness_other = t;
    harness_inside = inside;

    /* remembered lookups belong to the other list */
    exec_hash_invalidate_all();
  }

  return was;
}
#endif
