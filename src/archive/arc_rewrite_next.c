#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

/* the next source of a catenation (tar -A): the entries of the archive at path follow the
 * ones already copied. 0 ok, -1 failed (rw->err) */
int
arc_rewrite_next(struct arc_rewrite* rw, const char* path) {
  arc_io_close(&rw->rd);

  if(rw->rfd > 0)
    close(rw->rfd);

  rw->pending = rw->open = 0;

  if((rw->rfd = open(path, O_RDONLY)) < 0) {
    rw->err = strerror(errno);
    return -1;
  }

  if(arc_io_open_read(&rw->rd, NULL, rw->rfd) != 0) {
    rw->err = "Not a tar archive";
    return -1;
  }

  rw->done = 0;
  return 0;
}

#endif
