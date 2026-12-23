#include "../uint64.h"
#include "../scan.h"

size_t
scan_sleb128(const char* src, int64* dest) {
  if(!src)
    return 0;

  return scan_sleb128n(src, SCAN_ULEB128_MAX, dest);
}