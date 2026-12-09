#include "../windoze.h"

#if WINDOWS_NATIVE
#include <errno.h>
#include <windows.h>
#include "../unix.h"

#ifndef SYMBOLIC_LINK_FLAG_DIRECTORY
#define SYMBOLIC_LINK_FLAG_DIRECTORY 0x1
#endif
#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

/* symlink(2) on top of CreateSymbolicLinkW().
 *
 *   const char*  oldpath  link target, stored verbatim ('/' becomes '\')
 *   const char*  newpath  the link to create
 * returns 0, or -1 with errno set.
 *
 * A directory target needs the DIRECTORY flag; it is found by resolving a
 * relative target against the link's own directory. A target that does
 * not exist yet makes a file link, as on POSIX.
 * ----------------------------------------------------------------------- */
int
symlink(const char* oldpath, const char* newpath) {
  wchar_t target[MAX_PATH * 2], lnk[MAX_PATH * 2], probe[MAX_PATH * 4];
  DWORD flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE, attr, err;
  int tl, ll, absolute;

  if((tl = wide_from_utf8(oldpath, target, MAX_PATH * 2)) < 0 || (ll = wide_from_utf8(newpath, lnk, MAX_PATH * 2)) < 0) {
    errno = ENAMETOOLONG;
    return -1;
  }

  absolute = target[0] == L'\\' || (target[0] && target[1] == L':');

  if(absolute) {
    lstrcpyW(probe, target);
  } else {
    int dir = ll;

    while(dir > 0 && lnk[dir - 1] != L'\\' && lnk[dir - 1] != L':')
      --dir;

    CopyMemory(probe, lnk, dir * sizeof(wchar_t));
    lstrcpyW(probe + dir, target);
  }

  attr = GetFileAttributesW(probe);

  if(attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
    flags |= SYMBOLIC_LINK_FLAG_DIRECTORY;

  if(CreateSymbolicLinkW(lnk, target, flags))
    return 0;

  err = GetLastError();

  /* before Windows 10 1703 the unprivileged flag is an invalid parameter */
  if(err == ERROR_INVALID_PARAMETER && CreateSymbolicLinkW(lnk, target, flags & ~SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE))
    return 0;

  errno = errno_from_win(err == ERROR_INVALID_PARAMETER ? GetLastError() : err);
  return -1;
}
#endif
