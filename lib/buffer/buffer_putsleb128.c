#include "../buffer.h"
#include "../fmt.h"

int
buffer_putsleb128(buffer* b, int64 v) {
  char tmp[FMT_ULEB128];
  return buffer_put(b, tmp, fmt_sleb128(tmp, v));
}