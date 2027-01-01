#include "../features.h"
#include "../expand.h"
#include "../../lib/byte.h"
#include "../../lib/path.h"

#if WITH_PARAM_REPLACE

/* append v[0..len) to out, each match of pat replaced by rep. A match is the
 * longest one at the leftmost position.
 *
 *   int  op   S_REPLACE (first match), S_REPLACEALL, S_REPLPFX (at the
 *             start only) or S_REPLSFX (at the end only)
 * ----------------------------------------------------------------------- */
void
expand_param_replace(
    stralloc* out, const char* v, size_t len, const stralloc* pat, const stralloc* rep, int op) {
  int utf8 = locale_is_utf8();
  int flags = utf8 ? PATH_FNM_UTF8 : 0;
  /* without a "*" a match is no longer than the pattern */
  int bounded = op != S_REPLSFX && byte_chr(pat->s, pat->len, '*') == pat->len;
  size_t i = 0;
  /* pat + "*": does any match begin here? asked once, not once per end */
  stralloc any = {0, 0, 0};

  if(!bounded && op != S_REPLSFX && pat->len && pat->s[pat->len - 1] != '\\') {
    stralloc_catb(&any, pat->s, pat->len);
    stralloc_catc(&any, '*');
  }

  /* an empty pattern only matches where it is anchored */
  if(pat->len || op >= S_REPLPFX)
    for(;;) {
      size_t j = bounded && pat->len * (utf8 ? 4 : 1) < len - i ? i + pat->len * (utf8 ? 4 : 1) : len;
      while(utf8 && j > i && j < len && (v[j] & 0xc0) == 0x80)
        j--;
      int found = !any.len || !path_fnmatch(any.s, any.len, v + i, len - i, flags);

      if(found)
        while(!(found = !path_fnmatch(pat->s, pat->len, v + i, j - i, flags)) && j > i && op != S_REPLSFX)
          do
            j--;
          while(utf8 && j > i && (v[j] & 0xc0) == 0x80);

      /* "*" matches an empty value */
      if(found && (j > i || op >= S_REPLPFX || !len)) {
        stralloc_catb(out, rep->s, rep->len);
        i = j;

        if(op != S_REPLACEALL || i == len)
          break;

        continue;
      }

      if(op == S_REPLPFX || i == len)
        break;

      do
        stralloc_catc(out, v[i++]);
      while(utf8 && i < len && (v[i] & 0xc0) == 0x80);
    }

  stralloc_catb(out, v + i, len - i);
  stralloc_free(&any);
}
#endif
