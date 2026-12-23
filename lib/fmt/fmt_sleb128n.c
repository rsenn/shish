#include "../uint64.h"
#include "../fmt.h"

size_t
fmt_sleb128n(char* dest, size_t len, int64 src) {
  uint64 z = ((uint64)src << 1) ^ (uint64)(src >> 63);
  return fmt_uleb128n(dest, len, z);
}