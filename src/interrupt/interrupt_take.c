#include "../interrupt.h"

/* consumes a pending interrupt: returns 1 and starts counting afresh
 * ----------------------------------------------------------------------- */
int
interrupt_take(void) {
  int r = interrupt_flag;

  interrupt_flag = 0;
  interrupt_counter = INTERRUPT_COUNTER_INIT;
  return r;
}
