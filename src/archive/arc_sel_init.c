#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <lib/byte.h>

void arc_sel_init(struct arc_sel* sel)
{
  byte_zero(sel, sizeof(*sel));
}

#endif