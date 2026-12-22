#ifndef INTERRUPT_H
#define INTERRUPT_H

/* interrupt handler for in-process work (builtins, filter chains)
 *
 * Long loops call interrupt_poll(); every INTERRUPT_COUNTER_INIT calls
 * (at once after a SIGINT) the handler runs. Nonzero means "stop now":
 * the loop returns early and the builtin reports status 130, as if a child
 * had died of SIGINT.
 *
 *   NULL handler   default: stop once interrupt_flag is set (SIGINT, see sh_sigignore())
 *   opaque         passed back to the handler unchanged
 * ----------------------------------------------------------------------- */
typedef int interrupt_fn(void* opaque);

#define INTERRUPT_COUNTER_INIT 1024

extern volatile int interrupt_counter; /* polls left before the handler runs */
extern volatile int interrupt_flag;    /* set by interrupt_catch() */
extern interrupt_fn* interrupt_handler;
extern void* interrupt_opaque;

void interrupt_set(interrupt_fn* fn, void* opaque);
int interrupt_slow(void);        /* runs the handler, resets the counter */
int interrupt_take(void);        /* returns and clears the flag */
void interrupt_catch(int sig);   /* SIGINT handler: sets the flag, forces the next poll */

/* 0 to go on, nonzero to stop */
#define interrupt_poll() (--interrupt_counter <= 0 ? interrupt_slow() : 0)

#endif
