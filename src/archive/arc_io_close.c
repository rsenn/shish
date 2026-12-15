#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/alloc.h"
#include "../../lib/byte.h"

void
arc_io_close(struct arc_io* io) {
  if(io->ar) {
    if(io->wr)
      archive_write_free(io->ar); /* closes it if arc_io_finish() did not */
    else {
      archive_read_close(io->ar);
      archive_read_free(io->ar);
    }
  }

  alloc_free(io->out);
  byte_zero(io, sizeof(*io));
}

#endif
