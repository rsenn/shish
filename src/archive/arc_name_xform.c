#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/stralloc.h"

/* name without its first strip components, leading "/" removed first:
 *   strip 1: "d/sub/b" -> "sub/b"   "/d/a" -> "a"   "d" -> skipped
 * a trailing "/" stays. 1 ok (out holds the result), 0 too few components */
int
arc_name_xform(stralloc* out, const char* name, unsigned flags, int strip) {
  (void)flags;

  while(*name == '/')
    name++;

  while(strip-- > 0) {
    while(*name && *name != '/')
      name++;

    if(!*name)
      return 0;

    while(*name == '/')
      name++;

    if(!*name)
      return 0;
  }

  out->len = 0;
  stralloc_cats(out, name);
  stralloc_nul(out);
  return 1;
}

#endif
