#include "../trace.h"
#include "../sh.h"
#include "../eval.h"
#include "../interrupt.h"
#include "../trap.h"

struct eval* eval_interrupt_frame;
int eval_interrupting;

/* poll Ctrl-C (SIGINT, or the web host's flag) at a command or loop boundary
 *
 *   trap '...' INT   the trap runs at the next trap_run_pending()
 *   trap '' INT      the interrupt is dropped
 *   no trap          interactive: unwind to the prompt, status 130
 *                    script: exit 130
 *
 * it unwinds as an "exit" (sh_async_exit keeps it going past each subshell),
 * which sh_raise_exit() aims at sh_loop()'s frame once no subshell is left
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

  eval_interrupting = sh_interactive && eval_interrupt_frame;
  sh_async_exit = 1;
  sh_raise_exit(130);
}
