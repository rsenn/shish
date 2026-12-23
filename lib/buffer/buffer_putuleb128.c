#include "../uint64.h"
#include "../buffer.h"
#include "../fmt.h"

int
buffer_putuleb128(buffer* b, uint64 v) {
  char tmp[FMT_ULEB128];
  return buffer_put(b, tmp, fmt_uleb128(tmp, v));
}