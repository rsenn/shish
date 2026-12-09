#include "../interrupt.h"
#include "../sh.h"

volatile int sh_interrupt_counter = SH_INTERRUPT_COUNTER_INIT;
volatile int sh_interrupt_flag;
sh_interrupt_fn* sh_interrupt_handler; /* NULL: sh_interrupt_default() */
void* sh_interrupt_opaque;

static int
sh_interrupt_default(void* opaque) {
  (void)opaque;
#ifdef WASI_TTY
  /* the host's Ctrl-C (or an AbortSignal, web/wasi-host.js) */
  if(wasi_tty_interrupted())
    sh_interrupt_flag = 1;
#endif
  return sh_interrupt_flag;
}

/* runs the handler; while it asks to stop, every poll asks it again
 * ----------------------------------------------------------------------- */
int
sh_interrupt_slow(void) {
  int r = (sh_interrupt_handler ? sh_interrupt_handler : sh_interrupt_default)(sh_interrupt_opaque);

  sh_interrupt_counter = r ? 0 : SH_INTERRUPT_COUNTER_INIT;
  return r;
}
