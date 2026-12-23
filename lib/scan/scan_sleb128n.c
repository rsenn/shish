#include "../uint64.h"
#include "../scan.h"

size_t
scan_sleb128n(const char* src, size_t len, int64* dest) {
  uint64 z;
  size_t r;

  if((r = scan_uleb128n(src, len, &z)) && dest)
    *dest = (int64)((z >> 1) ^ -(int64)(z & 1));

  return r;
}