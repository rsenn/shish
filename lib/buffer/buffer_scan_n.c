#include "../buffer.h"

size_t
buffer_scan_n(buffer* b, void* scan_fn, void* out) {
  size_t (*fn)(const char*, size_t, void*) = scan_fn;
  size_t n = fn(b ? buffer_PEEK(b) : NULL, b ? buffer_LEN(b) : 0, out);
  buffer_SKIP(b, n);
  return n;
}