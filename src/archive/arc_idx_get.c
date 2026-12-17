#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/byte.h"
#include "../../lib/str.h"

int
arc_idx_get(const struct arc_idx* ix, const char* name, time_t* mtime) {
  size_t n = str_len(name), j;

  if(!ix->cap)
    return 0;

  while(n > 1 && name[n - 1] == '/')
    n--;

  for(j = arc_idx_hash(name, n) & (ix->cap - 1); ix->slot[j].len; j = (j + 1) & (ix->cap - 1))
    if(ix->slot[j].len == n && byte_equal(ix->names.s + ix->slot[j].off, n, name)) {
      *mtime = ix->slot[j].mtime;
      return 1;
    }

  return 0;
}

#endif
