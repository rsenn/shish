#include "../windoze.h"
#include "../sig.h"

#include <signal.h>

#if !WINDOWS_NATIVE
#ifndef SI_KERNEL
#define SI_KERNEL 0x80
#endif

static sighandler_t_ref sig_tty_handlers[SHISH_NSIG];

static void
sig_tty_dispatch(int sig, siginfo_t* si, void* ctx) {
  (void)ctx;

  if(si->si_code == SI_KERNEL) {
    sig_tty_handlers[sig](sig);
  } else {
    sig_default(sig);
    raise(sig); /* blocked while this handler runs: delivered on return */
  }
}
#endif

/* f runs when the terminal sends sig (Ctrl-C), a kill(2) takes the default
 * action. A blocking call that sig interrupts is not restarted.
 * ----------------------------------------------------------------------- */
int
sig_catch_tty(int sig, sighandler_t_ref f) {
#if !WINDOWS_NATIVE
  struct sigaction sa;

  if(sig <= 0 || sig >= SHISH_NSIG)
    return -1;

  sig_tty_handlers[sig] = f;
  sa.sa_sigaction = sig_tty_dispatch;
  sa.sa_flags = SA_SIGINFO | SA_NORESTART;
  return sig_action(sig, &sa, 0);
#else
  (void)sig;
  (void)f;
  return -1;
#endif
}
