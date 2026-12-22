#include "../scan.h"

size_t scan_sleb128n(const char* src, size_t n, int64* dest) {
  uint64 z;
  size_t r = scan_uleb128n(src, n, &z);
  if (r && dest) *dest = (int64)((z >> 1) ^ -(int64)(z & 1));
  return r;
}

size_t
scan_sleb128(const char* src, int64* dest) {
  if(!src)
    return 0;

  return scan_sleb128n(src, FMT_ULEB128 + 1, dest);
}