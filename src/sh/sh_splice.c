#include "../harness.h"

#ifdef AST_HARNESS

/* apply sorted, non-overlapping byte-range edits; see harness.h
 * ----------------------------------------------------------------------- */
int
sh_splice(stralloc* out, const char* s, size_t n, const struct sh_edit* e, size_t ne) {
  size_t i, at = 0;

  for(i = 0; i < ne; i++)
    if(e[i].start < at || e[i].end < e[i].start || e[i].end > n)
      return -1;
    else
      at = e[i].end;

  for(at = i = 0; i < ne; i++) {
    stralloc_catb(out, s + at, e[i].start - at);
    stralloc_catb(out, e[i].text, e[i].len);
    at = e[i].end;
  }

  stralloc_catb(out, s + at, n - at);
  return 0;
}
#endif
