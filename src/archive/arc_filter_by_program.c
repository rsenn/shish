#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>

int
arc_filter_by_program(struct arc_io* io, const char* cmd) {
  return archive_write_add_filter_program(io->ar, cmd) == ARCHIVE_OK ? 0 : -1;
}

#endif
