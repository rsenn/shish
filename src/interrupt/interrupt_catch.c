#include "../interrupt.h"

/* SIGINT handler of an interactive shell: no work here, the running builtin
 * notices at its next interrupt_poll()
 * ----------------------------------------------------------------------- */
void
interrupt_catch(int sig) {
  (void)sig;
  interrupt_flag = 1;
  interrupt_counter = 0;
}
