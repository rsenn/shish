#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"

/* the writer format that keeps an archive's own: "gnu" when it cannot tell */
static const char*
arc_rewrite_format(struct archive* ar) {
  switch(archive_format(ar)) {
    case ARCHIVE_FORMAT_TAR_USTAR: return "ustar";
    case ARCHIVE_FORMAT_TAR_PAX_INTERCHANGE:
    case ARCHIVE_FORMAT_TAR_PAX_RESTRICTED: return "pax";
    case ARCHIVE_FORMAT_TAR: return "v7";
    default: return "gnu";
  }
}

int
arc_rewrite_open(struct arc_rewrite* rw, struct arc_io* wr, const char* path, int bs) {
  size_t n = str_len(path);
  const char* fmt = "gnu";
  mode_t mode = 0666 & ~(mode_t)0;
  struct stat st;
  int r;

  byte_zero(rw, sizeof(*rw));
  rw->wr = wr;
  rw->path = path;
  rw->rfd = rw->wfd = -1;

  if((rw->rfd = open(path, O_RDONLY)) < 0) {
    if(errno != ENOENT) {
      rw->err = strerror(errno);
      return -1;
    }

    rw->done = 1; /* GNU creates the archive */
  } else {
    if(fstat(rw->rfd, &st) == 0)
      mode = st.st_mode & 07777;

    if(arc_io_open_read(&rw->rd, NULL, rw->rfd) != 0) {
      rw->err = "Not a tar archive";
      return -1;
    }

    if((r = archive_read_next_header(rw->rd.ar, &rw->entry)) == ARCHIVE_EOF) {
      rw->done = 1;
      rw->entry = NULL;
    } else if(r < ARCHIVE_WARN) {
      rw->err = archive_error_string(rw->rd.ar);
      return -1;
    } else {
      if(archive_filter_code(rw->rd.ar, 0) != ARCHIVE_FILTER_NONE) {
        rw->err = "Cannot update compressed archives";
        return -1;
      }

      fmt = arc_rewrite_format(rw->rd.ar);
      rw->pending = 1;
    }
  }

  if(!(rw->tmp = alloc(n + 8))) {
    rw->err = "out of memory";
    return -1;
  }

  byte_copy(rw->tmp, n, path);
  byte_copy(rw->tmp + n, 8, ".XXXXXX");

  if((rw->wfd = mkstemp(rw->tmp)) < 0) {
    rw->err = strerror(errno);
    return -1;
  }

  rw->mode = mode;

  if(arc_io_new_write(wr) != 0) {
    rw->err = "out of memory";
    return -1;
  }

  archive_write_set_bytes_per_block(wr->ar, bs);
  archive_write_set_bytes_in_last_block(wr->ar, bs);

  if(arc_format_by_name(wr, fmt) != 0 || arc_io_open_write(wr, rw->wfd) != 0) {
    rw->err = archive_error_string(wr->ar);
    return -1;
  }

  return 0;
}

#endif
