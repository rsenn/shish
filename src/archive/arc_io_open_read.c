#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../filter.h"

/* hands libarchive what is buffered in the filter input: the bytes of the
 * previous call are consumed first, so the pointer stays valid until now */
static la_ssize_t
arc_io_read(struct archive* ar, void* client, const void** buf) {
  struct arc_io* io = client;
  const char* p;
  ssize_t n;

  if(io->held) {
    filter_in_skip(io->in, io->held);
    io->held = 0;
  }

  if((n = filter_in_peek(io->in, &p)) < 0) {
    archive_set_error(ar, 0, "read error");
    return -1;
  }

  io->held = (size_t)n;
  *buf = p;
  return n;
}

int
arc_io_open_read(struct arc_io* io, struct filter_in* in, int fd) {
  struct archive* ar;

  if(!(ar = archive_read_new()))
    return -1;

  io->ar = ar;
  io->in = in;
  io->held = 0;

  if(archive_read_support_format_all(ar) != ARCHIVE_OK || archive_read_support_filter_all(ar) != ARCHIVE_OK ||
     (in ? archive_read_open(ar, io, NULL, arc_io_read, NULL) : archive_read_open_fd(ar, fd, 10240)) != ARCHIVE_OK)
    return -1; /* io->ar stays for archive_error_string(); arc_io_close() frees it */

  return 0;
}

#endif
