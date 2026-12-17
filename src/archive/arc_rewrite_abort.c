#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <unistd.h>
#include "../../lib/alloc.h"

void
arc_rewrite_abort(struct arc_rewrite* rw) {
  if(rw->wfd > 0)
    close(rw->wfd);

  if(rw->tmp) {
    if(!rw->renamed)
      unlink(rw->tmp);

    alloc_free(rw->tmp);
  }

  if(rw->rfd > 0)
    close(rw->rfd);

  arc_io_close(&rw->rd);
  rw->tmp = NULL;
  rw->wfd = rw->rfd = -1;
  rw->done = 1;
}

#endif
