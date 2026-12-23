#include "../strview.h"

#define CLAMP(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))

strview
strview_substring(const strview* src, int off, int len) {
  size_t n = strview_SIZE(src);

  off = CLAMP((off < 0 ? off + n : off), 0, n);
  len = CLAMP((len < 0 ? len + n : len) - off, 0, (n - off));

  return (strview){strview_PEEK(src, off), len};
}
