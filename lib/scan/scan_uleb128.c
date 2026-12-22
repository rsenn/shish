#include "../scan.h"

size_t
scan_uleb128n(const char* src, size_t n, uint64* dest) {
  uint64 result = 0;
  unsigned int shift = 0;
  size_t i;

  if(!src || n == 0)
    return 0;

  for(i = 0; i < n; i++) {
    unsigned char byte = (unsigned char)src[i];

    if(shift == 63) {
      /* 10th byte: only bit 0 fits in uint64, and continuation must be 0. */
      if(byte > 0x01U)
        return 0;

      result |= (uint64)byte << 63;

      if(dest)
        *dest = result;

      return i + 1;
    }

    result |= (uint64)(byte & 0x7fU) << shift;

    if((byte & 0x80U) == 0) {
      if(dest)
        *dest = result;

      return i + 1;
    }

    shift += 7;
  }

  /* Ran out of bytes before terminating byte (0xxxxxxx). */
  return 0;
}

size_t
scan_uleb128(const char* src, uint64* dest) {
  if(!src)
    return 0;

  return scan_uleb128n(src, FMT_ULEB128, dest);
}