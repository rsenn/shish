#include "../fmt.h"

size_t fmt_sleb128(char* dest, int64 src) {
  uint64 z = ((uint64)src << 1) ^ (uint64)(src >> 63);
  return fmt_uleb128(dest, z);
}