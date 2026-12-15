#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/byte.h"

void
arc_io_close(struct arc_io* io) {
  if(io->ar) {
    archive_read_close(io->ar);
    archive_read_free(io->ar);
  }

  byte_zero(io, sizeof(*io));
}

#endif
