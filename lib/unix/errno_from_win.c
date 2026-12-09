#include "../windoze.h"

#if WINDOWS_NATIVE
#include <errno.h>
#include <windows.h>
#include "../unix.h"

/* maps a GetLastError() value to the errno a POSIX caller expects. */
int
errno_from_win(unsigned long e) {
  switch(e) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return ENOENT;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS: return EEXIST;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD: return EPERM;
    case ERROR_NOT_SAME_DEVICE: return EXDEV;
    case ERROR_NOT_A_REPARSE_POINT: return EINVAL;
    case ERROR_FILENAME_EXCED_RANGE: return ENAMETOOLONG;
    default: return EINVAL;
  }
}
#endif
