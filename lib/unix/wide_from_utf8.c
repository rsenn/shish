#include "../windoze.h"

#if WINDOWS_NATIVE
#include <windows.h>
#include "../unix.h"

/* UTF-8 -> UTF-16 with '/' turned into '\', as every Win32 path call
 * and reparse-point target wants it.
 *
 *   const char*  s   NUL-terminated UTF-8 path
 *   wchar_t*     w   output buffer
 *   int          n   room in w, in wchar_t units
 * returns the length written without the NUL, or -1 (too long / invalid)
 * ----------------------------------------------------------------------- */
int
wide_from_utf8(const char* s, wchar_t* w, int n) {
  int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  int i;

  if(len <= 0)
    return -1;

  for(i = 0; i < len; ++i)
    if(w[i] == L'/')
      w[i] = L'\\';

  return len - 1;
}
#endif
