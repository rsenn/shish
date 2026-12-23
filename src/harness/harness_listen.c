#include "../harness.h"

#ifdef HARNESS_MODE
#include "../sh.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int harness_control_fd = -1;
int harness_listen_fd = -1;
pid_t harness_owner;

static char harness_path[sizeof(((struct sockaddr_un*)0)->sun_path)];

/* the socket goes with the shell that made it, not with a forked child */
static void
harness_unlink(void) {
  if(harness_owner == getpid())
    unlink(harness_path);
}

void
harness_listen(const char* path) {
  struct sockaddr_un sa;
  size_t len = str_len(path);
  int s;
  mode_t mask;

  byte_zero(&sa, sizeof(sa));
  sa.sun_family = AF_UNIX;

  if(len >= sizeof(sa.sun_path)) {
    errno = ENAMETOOLONG;
  } else if((s = socket(AF_UNIX, SOCK_STREAM, 0)) != -1) {
    byte_copy(sa.sun_path, len, path);
    mask = umask(0077);

    if(!bind(s, (struct sockaddr*)&sa, sizeof(sa))) {
      byte_copy(harness_path, len, path);
      harness_owner = getpid();
      atexit(harness_unlink);

      if(!listen(s, 1) && fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK) != -1)
        harness_listen_fd = fcntl(s, F_DUPFD_CLOEXEC, HARNESS_FD);
    }

    umask(mask);
    close(s);
  }

  if(harness_listen_fd == -1) {
    sh_error_errno(path);
    sh_exit(2);
  }
}
#endif
