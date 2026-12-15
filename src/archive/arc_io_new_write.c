#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/alloc.h"

#define ARC_CHUNK (65536 + 10240)

int
arc_io_new_write(struct arc_io* io) {
  if(!(io->ar = archive_write_new()))
    return -1;

  if(!(io->out = alloc(ARC_CHUNK))) {
    archive_write_free(io->ar);
    io->ar = NULL;
    return -1;
  }

  io->cap = ARC_CHUNK;
  io->len = 0;
  io->wr = 1;
  return 0;
}

#endif
