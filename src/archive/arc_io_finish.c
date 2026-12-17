#include "../archive.h"

#include <archive.h>

int
arc_io_finish(struct arc_io* io) {
  return archive_write_close(io->ar) == ARCHIVE_OK ? 0 : -1;
}
