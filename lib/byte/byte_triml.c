#include "../byte.h"

const char*
byte_triml(const char* x, size_t* n, const char* trimchars, unsigned int trimcharslen) {
  size_t pos, len = *n;

  for(pos = 0; pos < len; ++pos)
    if(byte_chr(trimchars, trimcharslen, x[pos]) == trimcharslen)
      break;

  *n = len - pos;
  return x + pos;
}
