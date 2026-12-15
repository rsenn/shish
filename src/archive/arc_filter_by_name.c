#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>

int
arc_filter_by_name(struct arc_io* io, const char* name) {
  if(archive_write_add_filter_by_name(io->ar, name) < ARCHIVE_WARN) /* WARN: an external program does it */
    return -1;

  /* the last block is not padded to 10240: zeros after a compressed stream are no stream */
  archive_write_set_bytes_in_last_block(io->ar, 1);
  return 0;
}

#endif
