#include "../windoze.h"
#include "../sig.h"

#include <signal.h>

int
sig_action(int sig, struct sigaction const* new, struct sigaction* old) {
#if !WINDOWS_NATIVE
  struct sigaction sanew, saold;

  if(((new->sa_flags & SA_MASKALL) ? sigfillset(&sanew.sa_mask) : sigemptyset(&sanew.sa_mask)) == -1)
    return -1;

  sanew.sa_handler = new->sa_handler;
  sanew.sa_flags = (new->sa_flags & SA_NOCLDSTOP) ? SA_NOCLDSTOP : 0;
#ifdef SA_SIGINFO
  if(new->sa_flags & SA_SIGINFO) {
    sanew.sa_flags |= SA_SIGINFO;
    sanew.sa_sigaction = new->sa_sigaction;
  }
#endif
#ifndef FLAG_PREFERSELECT
  if(!(new->sa_flags & SA_NORESTART))
    sanew.sa_flags |= SA_RESTART;
#endif

  if(sigaction(sig, &sanew, &saold) < 0)
    return -1;

  if(old) {
    int r = sigismember(&saold.sa_mask, (sig == SIGTERM) ? SIGPIPE : SIGTERM);

    if(r < 0)
      return -1;

    old->sa_flags = 0;

    if(r)
      old->sa_flags |= SA_MASKALL;

    if(saold.sa_flags & SA_NOCLDSTOP)
      old->sa_flags |= SA_NOCLDSTOP;

    if(!(saold.sa_flags & SA_RESTART))
      old->sa_flags |= SA_NORESTART;

    old->sa_handler = saold.sa_handler;
#ifdef SA_SIGINFO
    if(saold.sa_flags & SA_SIGINFO) {
      old->sa_flags |= SA_SIGINFO;
      old->sa_sigaction = saold.sa_sigaction;
    }
#endif
  }

  return 0;
#else
  /* mingw's <signal.h> has no sigaction/mask API at all -- fail
   * honestly instead of leaving this symbol undefined at link time. */
  (void)sig;
  (void)new;
  (void)old;
  return -1;
#endif
}
