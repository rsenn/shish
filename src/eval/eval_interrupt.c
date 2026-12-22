#include "../fd.h"
#include "../trace.h"
#include "../sh.h"
#include "../eval.h"
#include "../interrupt.h"
#include "../expand.h"
#include "../fdstack.h"
#include "../source.h"
#include "../trap.h"
#include "../vartab.h"

#include <setjmp.h>

jmp_buf eval_interrupt_jmp;
struct eval* eval_interrupt_frame;
int eval_interrupting;

/* poll Ctrl-C (SIGINT, or the web host's flag) at a command or loop boundary
 *
 *   trap '...' INT   the trap runs at the next trap_run_pending()
 *   trap '' INT      the interrupt is dropped
 *   no trap          interactive: unwind to the prompt, status 130
 *                    script: exit 130
 *
 * the unwinding is eval_exit(), which leaves each subshell, pipeline and
 * command substitution through its own cleanup (sh_async_exit keeps it going)
 * and pops the function frames. no subshell left: eval_interrupt_land().
 * ----------------------------------------------------------------------- */
void
eval_interrupt_poll(void) {
#ifdef WASI_TTY
  /* every boundary asks the host: no counter, a Ctrl-C raises no signal here */
  if(!sh_interrupt_slow())
    return;
#else
  if(!sh_interrupt_poll())
    return;
#endif

  sh_interrupt_take();

  TRACE(TRACE_EVAL, "interrupt");

  if(trap_interrupt())
    return;

  if(!sh_interactive || !eval_interrupt_frame)
    sh_exit(130);

  eval_interrupting = 1;
  sh_async_exit = 1;
  eval_exit(130);
  eval_interrupt_land();
}

/* jump back to the prompt, from eval_interrupt_poll() or from sh_exit() once
 * eval_exit() has no subshell left to enter
 * ----------------------------------------------------------------------- */
void
eval_interrupt_land(void) {
  struct eval* j = eval_interrupt_frame;

  if(!eval_interrupting)
    return;

  eval_interrupting = 0;
  eval_pending_clear();
  sh_async_exit = 0;
  eval = j;

  while(fdstack != j->fdstack)
    fdstack_pop(fdstack);

  while(varstack != j->varstack)
    vartab_pop(varstack);

  while(source && source != j->source) {
    struct fd* f = source->fd;
    source_pop();

    if(f)
      fd_pop(f);
  }

  arena_rewind(&expand_arena, j->apos);
  wordlist_pool_release(j->pool);
  longjmp(eval_interrupt_jmp, 1);
}

