#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <lib/alloc.h>
#include <lib/byte.h>
#include <lib/str.h>

int arc_sel_add(struct arc_sel* sel, const char* pat, int excl, unsigned flags)
{
  size_t n = sel->n;
  size_t cap = sel->cap;
  if (n == cap) {
    size_t ncap = cap ? cap * 2 : 4;
    void* np = alloc_re(sel->p, ncap * sizeof(*sel->p));
    if (!np) return -1;
    sel->p = np;
    sel->cap = ncap;
  }
  char* p = str_dup(pat);
  if (!p) return -1;
  sel->p[n].pat = p;
  sel->p[n].excl = excl;
  sel->p[n].used = 0;
  sel->p[n].anchored = (flags & ARC_SEL_ANCHORED) != 0;
  sel->p[n].wild = (flags & ARC_SEL_WILD) != 0;
  sel->p[n].slash = (flags & ARC_SEL_SLASH) != 0;
  sel->n = n + 1;
  return 0;
}

#endif