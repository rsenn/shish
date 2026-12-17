#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/str.h"

int
arc_format_by_name(struct arc_io* io, const char* name) {
  if(!name || str_equal(name, "gnu") || str_equal(name, "oldgnu"))
    return archive_write_set_format_gnutar(io->ar) == ARCHIVE_OK ? 0 : -1;

  if(str_equal(name, "v7"))
    return archive_write_set_format_v7tar(io->ar) == ARCHIVE_OK ? 0 : -1;

  if(str_equal(name, "ustar"))
    return archive_write_set_format_ustar(io->ar) == ARCHIVE_OK ? 0 : -1;

  if(str_equal(name, "pax") || str_equal(name, "posix"))
    return archive_write_set_format_pax(io->ar) == ARCHIVE_OK ? 0 : -1;

  return -1;
}

#endif
