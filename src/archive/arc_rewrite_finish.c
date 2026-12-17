#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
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

#endif
