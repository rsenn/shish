#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>

int
arc_rewrite_step(struct arc_rewrite* rw, int (*keep)(void* ctx, struct archive_entry* e), void* ctx) {
  struct archive* rd = rw->rd.ar;
  struct archive* wr = rw->wr->ar;
  int r;

  if(rw->done)
    return 0;

  if(rw->open) { /* the data of the entry being kept, one block */
    const void* buf;
    size_t n;
    la_int64_t off;

    if((r = archive_read_data_block(rd, &buf, &n, &off)) == ARCHIVE_OK) {
      if(archive_write_data(wr, buf, n) < 0) {
        rw->err = archive_error_string(wr);
        return -1;
      }

      return 1;
    }

    rw->open = 0;

    if(r != ARCHIVE_EOF) {
      rw->err = archive_error_string(rd);
      return -1;
    }

    if(archive_write_finish_entry(wr) != ARCHIVE_OK) {
      rw->err = archive_error_string(wr);
      return -1;
    }

    return 1;
  }

  if(rw->pending)
    rw->pending = 0;
  else if((r = archive_read_next_header(rd, &rw->entry)) == ARCHIVE_EOF) {
    rw->done = 1;
    return 0;
  } else if(r < ARCHIVE_WARN) {
    rw->err = archive_error_string(rd);
    return -1;
  }

  if(keep && !keep(ctx, rw->entry)) {
    archive_read_data_skip(rd);
    return 1;
  }

  if(archive_write_header(wr, rw->entry) != ARCHIVE_OK) {
    rw->err = archive_error_string(wr);
    return -1;
  }

  rw->open = 1;
  return 1;
}

#endif
