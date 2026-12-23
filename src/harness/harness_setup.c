#include "../harness.h"

#ifdef HARNESS_MODE
#include "../sh.h"
#include <unistd.h>

void
harness_setup(const char* setup, const char* control) {
  if(access(setup, R_OK)) {
    sh_error_errno(setup);
    sh_exit(2);
  }

  /* what setup defines is the harness's */
  harness_swap(1);
  sh_source(setup);
  harness_swap(0);

  if(control) {
    harness_listen(control);
    harness_poll();
  }
}
#endif
