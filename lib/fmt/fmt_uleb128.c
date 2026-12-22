#include "../fmt.h"
#include "../typedefs.h"

size_t
fmt_uleb128(char* dest, uint64 val) {
  size_t len = 0;

  do {
    unsigned char byte = (unsigned char)(val & 0x7f);

    if((val >>= 7))
      byte |= 0x80;
  
    if(dest)
      dest[len] = (char)byte;
  
    len++;
  } while(val != 0);

  return len;
}
