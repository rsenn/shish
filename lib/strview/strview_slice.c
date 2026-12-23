#include "../strview.h"

#define CLAMP(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))

strview
strview_slice(const strview* src, int start, int end) {
  size_t n = strview_SIZE(src);

  start = CLAMP(start < 0 ? start + n : start, 0, n);
  end = CLAMP(end < 0 ? end + n : end, start, n);

  return (strview){strview_PEEK(src, start), end - start};
}
