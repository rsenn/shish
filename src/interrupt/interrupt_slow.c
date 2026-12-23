#include "../interrupt.h"
#include "../sh.h"

volatile int interrupt_counter = INTERRUPT_COUNTER_INIT;
volatile int interrupt_flag;
interrupt_fn* interrupt_handler; /* NULL: interrupt_default() */
void* interrupt_opaque;

static int
interrupt_default(void* opaque) {
  (void)opaque;
#ifdef WASI_TTY
  /* the host's Ctrl-C (or an AbortSignal, web/wasi-host.js) */
  if(wasi_tty_interrupted())
    interrupt_flag = 1;
#endif
  return interrupt_flag;
}

/* runs the handler; while it asks to stop, every poll asks it again
 * ----------------------------------------------------------------------- */
int
interrupt_slow(void) {
  int r = (interrupt_handler ? interrupt_handler : interrupt_default)(interrupt_opaque);

  interrupt_counter = r ? 0 : INTERRUPT_COUNTER_INIT;
  return r;
}
