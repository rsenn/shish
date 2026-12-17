#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"
#include "../../lib/str.h"

/* FNV-1a over the name without trailing slashes */
size_t
arc_idx_hash(const char* name, size_t n) {
  size_t h = 2166136261u, i;

  for(i = 0; i < n; i++)
    h = (h ^ (unsigned char)name[i]) * 16777619u;

  return h;
}

static int
arc_idx_grow(struct arc_idx* ix) {
  size_t ncap = ix->cap ? ix->cap * 2 : 256, i;
  struct arc_idx_slot* ns = alloc_zero(ncap * sizeof(*ns));

  if(!ns)
    return -1;

  for(i = 0; i < ix->cap; i++) {
    size_t j;

    if(!ix->slot[i].len)
      continue;

    for(j = arc_idx_hash(ix->names.s + ix->slot[i].off, ix->slot[i].len) & (ncap - 1); ns[j].len; j = (j + 1) & (ncap - 1)) {}

    ns[j] = ix->slot[i];
  }

  alloc_free(ix->slot);
  ix->slot = ns;
  ix->cap = ncap;
  return 0;
}

int
arc_idx_add(struct arc_idx* ix, const char* name, time_t mtime) {
  size_t n = str_len(name), j;

  while(n > 1 && name[n - 1] == '/')
    n--;

  if(ix->used * 2 >= ix->cap && arc_idx_grow(ix) != 0)
    return -1;

  for(j = arc_idx_hash(name, n) & (ix->cap - 1); ix->slot[j].len; j = (j + 1) & (ix->cap - 1))
    if(ix->slot[j].len == n && byte_equal(ix->names.s + ix->slot[j].off, n, name)) {
      if(mtime > ix->slot[j].mtime)
        ix->slot[j].mtime = mtime; /* the newest copy counts */

      return 0;
    }

  ix->slot[j].off = ix->names.len;
  ix->slot[j].len = n;
  ix->slot[j].mtime = mtime;
  ix->used++;
  return stralloc_catb(&ix->names, name, n) ? 0 : -1;
}

#endif
