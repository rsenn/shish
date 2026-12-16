#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <lib/alloc.h>
#include <lib/byte.h>

void arc_sel_free(struct arc_sel* sel)
{
  size_t i;
  for (i = 0; i < sel->n; i++) {
    if (sel->p[i].pat) alloc_free(sel->p[i].pat);
  }
  if (sel->p) alloc_free(sel->p);
  byte_zero(sel, sizeof(*sel));
}

#endif