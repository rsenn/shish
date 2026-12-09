#include "../term.h"

#ifdef HAVE_WINSIZE
struct winsize term_size;
#endif

/* get window size on a resize interrupt
 * ----------------------------------------------------------------------- */
void
term_winsize(void) {
#ifdef HAVE_WINSIZE
#ifndef WINSIZE_FROM_REPORT /* there the host's size report sets term_size, see term_ansi() */
  struct winsize sz;

  if(ioctl(term_input.fd, TIOCGWINSZ, &sz) == 0)
    term_size = sz;
#endif
#endif
}
