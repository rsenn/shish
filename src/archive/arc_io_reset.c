#include "../archive.h"

void
arc_io_reset(struct arc_io* io) {
  io->len = 0;
}
