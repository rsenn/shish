#include "../sh.h"
#include "../eval.h"
#include "../trace.h"

/* "exit" from inside the evaluator: end the nearest subshell, running its
   EXIT trap here, or the process when there is none (does not return then).
   otherwise the caller must return at once, see EVAL_UNWINDING() */
void
sh_raise_exit(int code) {
  struct eval* e;

  if(EVAL_UNWINDING())
    return;

  for(e = eval; e; e = e->parent)
    if(e->jump && (e->flags & (E_ROOT | E_SOURCE)) == E_ROOT)
      break;

  if(!e) {
    /* Ctrl-C with no subshell left: back to the prompt */
    if(eval_interrupting) {
      eval_pending.kind = J_EXIT;
      eval_pending.value = code;
      eval_pending.target = eval_interrupt_frame;
      return;
    }

    sh_exit(code);
    return;
  }

  TRACE(TRACE_EVAL, "raise_exit", trace_int("code", code));

  if(e->destructor)
    code = e->destructor(code);

  /* an "exit" in the trap has already set its own status */
  if(eval_pending.kind != J_EXIT) {
    eval_pending.kind = J_EXIT;
    eval_pending.value = code;
    eval_pending.target = e;
  }
}
