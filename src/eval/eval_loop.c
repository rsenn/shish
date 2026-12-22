#include "../eval.h"
#include "../trace.h"
#include "../tree.h"
#include "../sh.h"

/* evaluate while/until-loop (3.9.4.5 - 3.9.4.6)
 * ----------------------------------------------------------------------- */
int
eval_loop(struct eval* e, struct nloop* nloop) {
  struct eval en;
  int retcode = (nloop->id == N_WHILE) ? 0 : 1;
  int ret = 0;
  int ran = 0;
  int status = 0;

  eval_push(&en, E_LOOP);
  TRACE(TRACE_EVAL, "loop", trace_raw("kind", nloop->id == N_WHILE ? "while" : "until"));

  en.jump = 1;

  /* POSIX 2.9.4: the loop's status is that of the last command of its body
     (0 if it never ran), which the body leaves in e->exitcode */
  /* E_EXIT ("tail command, exec instead of forking, see eval_tree.c")
     bled down from our own caller must never reach the test or the
     body: unlike eval_if()'s branch (taken at most once, genuinely
     terminal), no single iteration here is guaranteed to be the
     loop's last -- exec()ing out of an early iteration would replace
     the process before the test or a later iteration ever ran again
     (pipeline-compound-commands-broken: same root cause as eval_if.c,
     "echo x | while ...; do cat; done" produced no output). Masking
     it off for every iteration is safe: eval_tree()'s own copy of
     this same "ex" logic, in whichever caller dispatched to
     eval_loop() in the first place, still fires sh_exit() once this
     whole loop returns below. */
  e->flags &= ~E_EXIT;

  for(;;) {
    eval_interrupt_poll();

    if(EVAL_UNWINDING())
      break;

    /* the controlling list of a while/until is exempt from "set -e"
       in its entirety -- see errexit_suppress's own comment (eval.h). */
    errexit_suppress++;
    ret = eval_tree(e, nloop->test, E_LIST);
    errexit_suppress--;
    TRACE(TRACE_EVAL, "loop.test", trace_int("status", ret), trace_int("continue", ret == retcode));

    if(EVAL_UNWINDING()) {
      ran = 0;

      if(eval_loop_next(&en))
        continue;

      break;
    }

    if(ret != retcode)
      break;

    /* evaluate loop body */
    eval_tree(e, nloop->cmds, E_LIST);
    ran = 1;
    /* snapshot right away -- the *next* iteration's test re-run
       (above) also executes against this same "e" and overwrites
       e->exitcode with its own (by definition different, or the loop
       would never terminate) result before we get back around to
       checking "ran" below, otherwise leaving the loop's reported
       status as that of its final, loop-ending *test* instead of its
       last real body command. */
    status = e->exitcode;

    if(EVAL_UNWINDING() && !eval_loop_next(&en))
      break;
  }

  if(ran)
    en.exitcode = status;

  return sh->exitcode = eval_pop(&en);
}
