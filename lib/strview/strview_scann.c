#include "../strview.h"

size_t
strview_scann(const strview* v, size_t* pos, void* scan_fn, void* out) {
  size_t (*fn)(const char*, size_t, void*) = scan_fn;
  size_t n = fn((v && pos) ? strview_PEEK(v, *pos) : NULL, (v && pos) ? strview_LEN(v, *pos) : 0, out);
  *pos += n;
  return n;
}