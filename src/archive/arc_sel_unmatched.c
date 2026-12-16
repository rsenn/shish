#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

const char* arc_sel_unmatched(struct arc_sel* sel, size_t* i)
{
  for (; *i < sel->n; (*i)++) {
    if (!sel->p[*i].excl && !sel->p[*i].used) {
      return sel->p[*i].pat;
    }
  }
  return 0;
}

#endif