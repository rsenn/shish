#include "../scan.h"

/* decode the backslash escapes of `echo` from src[0..len) into
 * dst. returns the decoded length, not the bytes consumed like other scan_*:
 *
 *   \a \b \e \f \n \r \t \v \\   single-char escapes
 *   \c                           sets *stop, the rest is ignored
 *   \0NNN                        octal
 *   \xHH                         hex
 *   anything else                '\' and the next byte stay as they are
 *
 * dst holds len bytes, decoding never grows. src[len] must be readable, a
 * trailing '\' looks one byte past len.
 * ----------------------------------------------------------------------- */
size_t
scan_unescape(const char* src, size_t len, char* dst, int* stop) {
  size_t k = 0, j;

  for(j = 0; j < len; j++) {
    int ch = (unsigned char)src[j];

    if(ch == '\\') {
      size_t n = 1;

      switch(src[j + 1]) {
        case 'a': ch = '\a'; break;
        case 'c': *stop = 1; return k;

        case 'x':
          if((n = scan_xchar(&src[j + 2], (unsigned char*)&ch)) > 0)
            ++n;
          break;

        case '0': n = scan_8int(&src[j + 1], (unsigned int*)&ch); break;

        case 'E':
        case 'e': ch = '\033'; break;
        case 'f': ch = '\014'; break;
        case 'n': ch = '\n'; break;
        case 'r': ch = '\r'; break;
        case 't': ch = '\t'; break;
        case 'v': ch = '\v'; break;
        case 'b': ch = '\010'; break;
        case '\\': ch = '\\'; break;
        default: n = 0; break;
      }

      if(n > 0) {
        dst[k++] = ch;
        j += n;
        continue;
      }
    }

    dst[k++] = ch;
  }

  return k;
}
