#include "../trace.h"
#include "../sh.h"
#include "../eval.h"

void
eval_return(int value) {
  struct eval *e, *f = NULL;

  /* stop at the nearest E_FUNCTION frame *or* the nearest E_ROOT one
     (a subshell -- eval_subshell.c -- or a command substitution --
     expand_command.c), whichever comes first walking outward.
     POSIX/bash treat "return" inside a subshell the same as "exit"
     for that subshell: it terminates the subshell with that status
     and does not propagate to whatever function the subshell itself
     happens to be nested in. eval_exit() already searches for
     E_ROOT for exactly this reason (see its own comment); searching
     only for E_FUNCTION here missed the subshell case entirely --
     "f() { (return 5); echo after; }; f" jumped straight out through
     f itself, silently skipping the subshell boundary, "echo after"
     never running, and f's own exit status coming out as 5 instead
     of whatever ran after the subshell. */
  for(e = eval; e; e = e->parent) {
    if(e->jump && (e->flags & (E_FUNCTION | E_ROOT))) {
      f = e;
      break;
    }
  }

  TRACE(TRACE_EVAL, "return", trace_int("value", value), trace_int("found", f != NULL));

  if(f) {
    if(f->destructor)
      value = f->destructor(value);

    /* unless the EXIT trap did "exit" */
    if(eval_pending.kind != J_EXIT) {
      eval_pending.kind = J_RETURN;
      eval_pending.value = value;
      eval_pending.target = f;
    }

    /* a forked process has no caller to return to: its function or subshell ends here */
  } else if(sh_child) {
    sh_exit(value);
  }
}
