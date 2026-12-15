#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>

int
arc_filter_by_name(struct arc_io* io, const char* name) {
  return archive_write_add_filter_by_name(io->ar, name) == ARCHIVE_OK ? 0 : -1;
}

#endif
