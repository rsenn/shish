#ifndef INTERRUPT_H
#define INTERRUPT_H

/* interrupt handler for in-process work (builtins, filter chains)
 *
 * Long loops call sh_interrupt_poll(); every SH_INTERRUPT_COUNTER_INIT calls
 * (at once after a SIGINT) the handler runs. Nonzero means "stop now":
 * the loop returns early and the builtin reports status 130, as if a child
 * had died of SIGINT.
 *
 *   NULL handler   default: stop once sh_interrupt_flag is set (SIGINT, see sh_sigignore())
 *   opaque         passed back to the handler unchanged
 * ----------------------------------------------------------------------- */
typedef int sh_interrupt_fn(void* opaque);

#define SH_INTERRUPT_COUNTER_INIT 1024

extern volatile int sh_interrupt_counter; /* polls left before the handler runs */
extern volatile int sh_interrupt_flag;    /* set by sh_interrupt_catch() */
extern sh_interrupt_fn* sh_interrupt_handler;
extern void* sh_interrupt_opaque;

void sh_interrupt_set(sh_interrupt_fn* fn, void* opaque);
int sh_interrupt_slow(void);        /* runs the handler, resets the counter */
int sh_interrupt_take(void);        /* returns and clears the flag */
void sh_interrupt_catch(int sig);   /* SIGINT handler: sets the flag, forces the next poll */

/* 0 to go on, nonzero to stop */
#define sh_interrupt_poll() (--sh_interrupt_counter <= 0 ? sh_interrupt_slow() : 0)

#endif
