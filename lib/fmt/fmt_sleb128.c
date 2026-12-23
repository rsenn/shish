#include "../uint64.h"
#include "../fmt.h"

size_t
fmt_sleb128(char* dest, int64 src) {
  return fmt_sleb128n(dest, FMT_ULEB128, src);
}
