#include "../interrupt.h"

/* consumes a pending interrupt: returns 1 and starts counting afresh
 * ----------------------------------------------------------------------- */
int
sh_interrupt_take(void) {
  int r = sh_interrupt_flag;

  sh_interrupt_flag = 0;
  sh_interrupt_counter = SH_INTERRUPT_COUNTER_INIT;
  return r;
}
