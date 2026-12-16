#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <lib/path.h>
#include <lib/byte.h>
#include <lib/str.h>

static const char* strip_leading_dot(const char* s)
{
  return (s[0] == '.' && s[1] == '/') ? s + 2 : s;
}

static size_t len_no_trailing_slash(const char* s, size_t len)
{
  while (len && s[len - 1] == '/') len--;
  return len;
}

static int is_dir_prefix(const char* pat, size_t patlen, const char* name, size_t namelen)
{
  if (namelen < patlen) return 0;
  if (byte_equal(pat, patlen, name) && (namelen == patlen || name[patlen] == '/'))
    return 1;
  return 0;
}

int arc_sel_match(struct arc_sel* sel, const char* name)
{
  const char* n = strip_leading_dot(name);
  size_t nlen = len_no_trailing_slash(n, str_len(n));
  int have_include = 0;
  int selected = 0;
  size_t i;

  for (i = 0; i < sel->n; i++) {
    const char* pat = strip_leading_dot(sel->p[i].pat);
    size_t plen = len_no_trailing_slash(pat, str_len(pat));

    if (sel->p[i].excl) {
      int flags = PATH_FNM_NOESCAPE;
      if (!sel->p[i].slash) flags |= PATH_FNM_PATHNAME;
      int anchored = sel->p[i].anchored;

      const char* cur = n;
      size_t curlen = nlen;
      for (;;) {
        int hit = sel->p[i].wild ? path_fnmatch(pat, plen, cur, curlen, flags) == 0
                                 : (plen == curlen && byte_equal(pat, plen, cur));
        if (hit) {
          return -1;
        }
        if (anchored || curlen == 0) break;
        while (curlen && *cur != '/') { cur++; curlen--; }
        if (curlen == 0) break;
        cur++; curlen--;
      }
    } else {
      have_include = 1;
      if (is_dir_prefix(pat, plen, n, nlen)) {
        sel->p[i].used = 1;
        selected = 1;
      }
    }
  }

  if (have_include) return selected ? 1 : 0;
  return 1;
}

#endif