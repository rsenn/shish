#include "../trace.h"
#include "../sh.h"
#include "../eval.h"
#include "../fdstack.h"
#include "../vartab.h"
#include <assert.h>

int
eval_pop(struct eval* e) {
  int ret;

  assert(e == eval);

  ret = e->exitcode;

  while(fdstack != e->fdstack && &fdstack_root != fdstack)
    fdstack_pop(fdstack);

  while(varstack != e->varstack && &vartab_root != varstack)
    vartab_pop(varstack);

  TRACE(TRACE_EVAL, "pop", trace_flags("flags", e->flags, trace_eval_flags, 11), trace_int("status", ret));

  eval = e->parent;
  return ret;
}
