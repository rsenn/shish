#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/alloc.h"
#include "../../lib/byte.h"

/* appends libarchive's block to the chunk, which grows only for one that does not fit */
static la_ssize_t
arc_io_write(struct archive* ar, void* client, const void* buf, size_t n) {
  struct arc_io* io = client;

  (void)ar;

  if(io->len + n > io->cap) {
    io->cap = io->len + n;
    io->out = alloc_re(io->out, io->cap);
  }

  byte_copy(io->out + io->len, n, buf);
  io->len += n;
  return (la_ssize_t)n;
}

int
arc_io_open_write(struct arc_io* io, int fd) {
  return (fd >= 0 ? archive_write_open_fd(io->ar, fd) : archive_write_open(io->ar, io, NULL, arc_io_write, NULL)) ==
                 ARCHIVE_OK
             ? 0
             : -1;
}

#endif
