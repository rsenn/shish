#include "../uint64.h"
#include "../fmt.h"

size_t
fmt_uleb128(char* dest, uint64 src) {
  return fmt_uleb128n(dest, FMT_ULEB128, src);
}
