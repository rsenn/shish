#include "../uint64.h"
#include "../scan.h"

size_t
scan_uleb128(const char* src, uint64* dest) {
  if(!src)
    return 0;

  return scan_uleb128n(src, SCAN_ULEB128_MAX, dest);
}