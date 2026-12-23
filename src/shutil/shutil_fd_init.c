#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include <unistd.h>

#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../parse.h"

/* one-time fd-table setup shared by all entry points. Uses
 * fd_malloc() (heap), not the stack-allocated fd_allocb(), because
 * these fds must outlive this function across many exported calls. */
void
shutil_fd_init(void) {
  static int ready = 0;
  int e, v;
  struct fd* fd;

  if(ready)
    return;
  ready = 1;

  parse_exit_hook = shutil_exit_hook;

  fd_expected = STDERR_FILENO + 1;

  for(e = STDIN_FILENO; e <= STDERR_FILENO; e++) {
    int flags;

    if((flags = fdtable_check(e))) {
      fd = fd_mallocb();
      fd_push(fd, e, flags | FD_FREE);
      fd_setfd(fd, e);
    } else if(e < fd_expected)
      fd_expected = e;
  }

  fdtable_foreach(v) {
    fd_stat(fdtable[v]);
    fd_setbuf(fdtable[v], &fdtable[v][1], FD_BUFSIZE);
  }

  sh_argv0 = "shutil";
}
#endif
