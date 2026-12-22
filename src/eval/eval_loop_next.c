#include "../eval.h"

/* a jump left the body of loop "en": consume it if it is aimed at that loop.
   returns 1 to run the next iteration ("continue"), 0 to leave the loop */
int
eval_loop_next(struct eval* en) {
  int cont;

  if(eval_pending.target != en)
    return 0;

  cont = eval_pending.kind == J_CONTINUE;
  eval_pending_clear();
  return cont;
}
