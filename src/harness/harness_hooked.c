#include "../harness.h"

#ifdef HARNESS_MODE
#include "../tree.h"
#include "../../lib/str.h"

extern union node* harness_other;

int
harness_hooked(void) {
  union node* fn;
  int was = harness_swap(0);

  /* outside, harness_other is the harness's list */
  harness_swap(was);

  if(was)
    return 0;

  for(fn = harness_other; fn; fn = (union node*)fn->nfunc.next)
    if(str_equal(fn->nfunc.name, HARNESS_HOOK))
      return 1;

  return 0;
}
#endif
