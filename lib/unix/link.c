#include "../windoze.h"

#if WINDOWS_NATIVE
#include <errno.h>
#include <windows.h>
#include "../unix.h"

/* link(2): a hard link, via CreateHardLinkW(). Returns 0, or -1 with errno set. */
int
link(const char* oldpath, const char* newpath) {
  wchar_t from[MAX_PATH * 2], to[MAX_PATH * 2];

  if(wide_from_utf8(oldpath, from, MAX_PATH * 2) < 0 || wide_from_utf8(newpath, to, MAX_PATH * 2) < 0) {
    errno = ENAMETOOLONG;
    return -1;
  }

  if(CreateHardLinkW(to, from, NULL))
    return 0;

  errno = errno_from_win(GetLastError());
  return -1;
}
#endif
