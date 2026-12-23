#ifdef HAVE_CONFIG_H
#include "../../lib/open.h"
#include "config.h"
#endif

#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../../lib/alloc.h"
#include "../../lib/windoze.h"
#include <errno.h>
#if WINDOWS_NATIVE
#include <io.h>
#else
#include <unistd.h>
#endif

/* start reading a file on an (fd): memory-mapped when USE_MMAP and it has a
 * size, a plain read(2)-backed buffer otherwise.
 * ----------------------------------------------------------------------- */
int
fd_mmap(struct fd* d, const char* fname) {
  int e;
#if USE_MMAP
  int r;
#endif

  d->mode |= FD_FILE;

  if((e = open_file(fname, O_RDONLY | O_LARGEFILE, 0)) == -1) {
    sh_error_errno(fname);
    return -1;
  }

#if USE_MMAP
  fdtable_track(e, FDTABLE_LAZY);

  r = buffer_mmapread_fd(d->r, e);

  /* a fifo, device or /proc file reports no size: it has to be read(2) */
  if(!r && !d->r->n) {
    d->r->x = NULL;
  } else {
    close(e);
    fdtable_untrack(e);
    d->r->fd = -1;

    if(r) {
      d->r->n = 0; /* the failed map left the size there, with no data behind it */

      if(errno == ENODEV) /* what mmap() says about a directory */
        errno = EISDIR;

      sh_error_errno(fname);
      return -1;
    }

    e = -1;
  }

  if(e != -1)
#endif
  {
    /* keep the fd open behind a heap buffer: some callers (builtin_source) never call
       fd_needbuf()/fd_setbuf(), and fd_allocbuf() frees it along with the (fd) */
    fd_setfd(d, e);
    fd_allocbuf(d, FD_BUFSIZE);
#if !WINDOWS_NATIVE
    fcntl(e, F_SETFD, FD_CLOEXEC);
#endif
  }

  /* copy the name: the caller's string isn't guaranteed to outlive
     this (fd) */
  d->name = str_dup(fname);
  d->mode |= FD_FREENAME;

  return 0;
}
