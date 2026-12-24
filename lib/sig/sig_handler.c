#include "../windoze.h"
#include "../sig.h"

#include <signal.h>

/* sig_handler returns what is installed for sig, without changing it */
sighandler_t_ref
sig_handler(int sig) {
#if !WINDOWS_NATIVE
  struct sigaction sa;

  if(sigaction(sig, 0, &sa) == 0)
    return sa.sa_handler;
#else
  (void)sig;
#endif
  return SIG_ERR;
}
