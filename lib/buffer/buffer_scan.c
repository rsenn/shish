#include "../buffer.h"

size_t
buffer_scan(buffer* b, void* scan_fn, void* out) {
  size_t (*fn)(const char*, void*) = scan_fn;
  size_t n = fn(b ? buffer_PEEK(b) : NULL, out);
  buffer_SKIP(b, n);
  return n;
}