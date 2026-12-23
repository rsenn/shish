#include "../uint64.h"
#include "../scan.h"

size_t
scan_uleb128n(const char* src, size_t len, uint64* dest) {
  uint64 result = 0;
  unsigned int shift = 0;

  if(!src || len == 0)
    return 0;

  for(size_t i = 0; i < len; i++) {
    unsigned char byte = src[i];

    if(shift == 63) {
      /* 10th byte: only bit 0 fits in uint64, and continuation must be 0. */
      if(byte > 0x01u)
        return 0;

      result |= (uint64)byte << 63;

      if(dest)
        *dest = result;

      return i + 1;
    }

    result |= (uint64)(byte & 0x7fu) << shift;

    if((byte & 0x80u) == 0) {
      if(dest)
        *dest = result;

      return i + 1;
    }

    shift += 7;
  }

  /* Ran out of bytes before terminating byte (0xxxxxxx). */
  return 0;
}
