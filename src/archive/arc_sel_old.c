#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

/* 1: --newer / --after-date / --newer-mtime leaves the file out (not newer than the date).
 * ctime counts too unless the date is for the mtime only */
int
arc_sel_old(struct arc_sel* sel, time_t mtime, time_t ctime) {
  if(!sel->has_newer)
    return 0;

  if(mtime > sel->newer)
    return 0;

  return sel->newer_mtime || ctime <= sel->newer;
}

#endif
