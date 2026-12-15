#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

void
arc_io_reset(struct arc_io* io) {
  io->len = 0;
}

#endif
