#include "../sh.h"
#include "../interrupt.h"
#include "../../lib/sig.h"
#include "../../lib/windoze.h"
#include "builtin_config.h"

#if !WINDOWS_NATIVE
#include <signal.h>

int sh_async; /* this process is an asynchronous list ignoring INT/QUIT */

#include "../trap.h"

static const int sigmodes[] = {SIGINT, SIGQUIT, SIGTERM};
#endif

/* an interactive shell ignores QUIT and TERM for itself and catches INT
 * (interrupt_catch(), stops a running builtin), unless they were already
 * ignored on entry (then they stay ignored)
 * ----------------------------------------------------------------------- */
void
sh_sigmode_shell(void) {
#if !WINDOWS_NATIVE
  unsigned i;

  if(!sh_interactive)
    return;

  for(i = 0; i < sizeof(sigmodes) / sizeof(sigmodes[0]); i++) {
    int sig = sigmodes[i];
    sighandler_t_ref cur = sig_handler(sig);

    /* a trap's handler or an ignore already in place is left alone */
    if(sig_was_ignored(sig) || (cur != SIG_ERR && cur != SIG_DFL))
      continue;

    sig_catch(sig, sig == SIGINT ? interrupt_catch : SIG_IGN);
  }
#endif
}

/* POSIX 2.11: without job control, an asynchronous list ignores INT and QUIT
 * ----------------------------------------------------------------------- */
void
sh_sigmode_async(void) {
#if !WINDOWS_NATIVE
  sh_async = 1;
  sig_ignore(SIGINT);
  sig_ignore(SIGQUIT);
#endif
}

/* in a forked child, the ignore above must not be inherited: reset to
 * default unless the signal was ignored on entry or by "trap '' SIG"
 * ----------------------------------------------------------------------- */
void
sh_sigmode_child(void) {
#if !WINDOWS_NATIVE
  unsigned i;

  trap_reset_caught();

  if(!sh_interactive)
    return;

  for(i = 0; i < sizeof(sigmodes) / sizeof(sigmodes[0]); i++) {
    int sig = sigmodes[i];

    if(sig_was_ignored(sig) || (sh_async && sig != SIGTERM))
      continue;
    if(trap_ignores(sig))
      continue;
    sig_default(sig);
  }
#endif
}

#if !WINDOWS_NATIVE
#ifndef SI_KERNEL
#define SI_KERNEL 0x80
#endif

/* INT inside an in-process "( )": the terminal's Ctrl-C (SI_KERNEL) interrupts
 * like interrupt_catch(), a kill(2) from a process kills the shell, as it would
 * kill a forked subshell
 * ----------------------------------------------------------------------- */
static void
sh_sigmode_int(int sig, siginfo_t* si, void* ctx) {
  (void)ctx;

  if(si->si_code == SI_KERNEL) {
    interrupt_catch(sig);
  } else {
    sig_default(sig);
    raise(sig); /* blocked while this handler runs: delivered on return */
  }
}
#endif

/* "( )" runs in this process: sh_sigmode_child() reset INT to the
 * default, which would kill the shell on Ctrl-C. QUIT and TERM stay default.
 * ----------------------------------------------------------------------- */
void
sh_sigmode_subshell(void) {
#if !WINDOWS_NATIVE
  struct sigaction sa;

  if(sh_interactive && !sh_async && sig_handler(SIGINT) == SIG_DFL) {
    sa.sa_sigaction = sh_sigmode_int;
    sa.sa_flags = SA_SIGINFO | SA_NORESTART;
    sig_action(SIGINT, &sa, NULL);
  }
#endif
}
