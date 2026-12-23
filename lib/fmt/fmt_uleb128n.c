#include "../uint64.h"
#include "../fmt.h"

size_t
fmt_uleb128n(char* dest, size_t len, uint64 src) {
  size_t written = 0;

  do {
    unsigned char byte = src & 0x7fu;

    if((src >>= 7))
      byte |= 0x80u;

    if(dest && written < len)
      dest[written] = (char)byte;

    written++;
  } while(src != 0);

  return written;
}