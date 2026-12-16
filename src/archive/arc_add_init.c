#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/byte.h"

void
arc_add_init(struct arc_add* add, struct arc_io* io, struct arc_sel* sel) {
  byte_zero(add, sizeof(*add));
  add->io = io;
  add->sel = sel;
}

#endif
