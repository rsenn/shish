#include "../interrupt.h"

/* SIGINT handler of an interactive shell: no work here, the running builtin
 * notices at its next sh_interrupt_poll()
 * ----------------------------------------------------------------------- */
void
sh_interrupt_catch(int sig) {
  (void)sig;
  sh_interrupt_flag = 1;
  sh_interrupt_counter = 0;
}
