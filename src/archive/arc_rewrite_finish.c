#include "../archive.h"

#include <archive.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../lib/windoze.h"
#if WINDOWS_NATIVE
#include <io.h>
#define fchmod(fd, mode) 0 /* no mode bits on a Windows file handle */
#define fsync(fd) _commit(fd)
#endif
#include "../../lib/alloc.h"

int
arc_rewrite_finish(struct arc_rewrite* rw) {
  int r = 0;

  if(arc_io_finish(rw->wr) != 0) {
    rw->err = archive_error_string(rw->wr->ar);
    r = -1;
  } else if(fchmod(rw->wfd, rw->mode) != 0 || fsync(rw->wfd) != 0 || rename(rw->tmp, rw->path) != 0) {
    rw->err = strerror(errno);
    r = -1;
  } else {
    rw->renamed = 1;
  }

  arc_rewrite_abort(rw);
  return r;
}
