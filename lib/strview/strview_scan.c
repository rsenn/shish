#include "../strview.h"

size_t
strview_scan(const strview* v, size_t* pos, void* scan_fn, void* out) {
  size_t (*fn)(const char*, void*) = scan_fn;
  size_t n = fn((v && pos) ? strview_PEEK(v, *pos) : NULL, out);
  *pos += n;
  return n;
}