#include "../trace.h"
#include "../sh.h"
#include "../eval.h"

void
eval_jump(int levels, int cont) {
  struct eval* e;
  struct eval* j = NULL;
  for(e = eval; e; e = e->parent) {
    if(levels <= 0)
      break;

    /* a function call or subshell blocks break/continue (as in bash), but a
       loop already found inside it stays the target: "break 9" leaves the
       outermost loop reachable */
    if((e->flags & E_FUNCTION) || (e->flags & (E_ROOT | E_EVAL | E_SOURCE)) == E_ROOT)
      break;

    if(e->jump && (e->flags & E_LOOP)) {
      j = e;
      levels--;
    }
  }

  TRACE(TRACE_EVAL, "jump", trace_int("levels", levels), trace_int("cont", cont), trace_int("found", j != NULL));

  if(j) {
    eval_pending.kind = cont ? J_CONTINUE : J_BREAK;
    eval_pending.target = j;
  }
}
