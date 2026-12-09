<<<<<<< HEAD
#include "../byte.h"
#include "../windoze.h"

#if WINDOWS_NATIVE

#include "../ioctlcmd.h"
#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <tchar.h>
#include <windows.h>
#include <winioctl.h>

#define SE_CREATE_SYMBOLIC_LINK_NAME TEXT("SeCreateSymbolicLinkPrivilege")

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD) - 1)
#endif

static BOOL
AcquireSymlinkPriv(LPCTSTR lpLinkName) {
  HANDLE hToken;
  TOKEN_PRIVILEGES TokenPriv;
  BOOL result;

  if(!LookupPrivilegeValue(NULL, SE_CREATE_SYMBOLIC_LINK_NAME, &TokenPriv.Privileges[0].Luid))
    /* Windows XP */
    return TRUE;

  TokenPriv.PrivilegeCount = 1;
  TokenPriv.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

  if(!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &hToken))
    return FALSE;

  result = AdjustTokenPrivileges(hToken, FALSE, &TokenPriv, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
  CloseHandle(hToken);

  return result;
}

static BOOL
CreateSymlink(LPCTSTR lpLinkName, LPCTSTR lpTargetName, LPSECURITY_ATTRIBUTES lpsa) {
  REPARSE_DATA_BUFFER rdb;
  HANDLE hFile;
  TCHAR namebuf[MAX_PATH + 6];
  DWORD cb;
  DWORD attr;
  BOOL isDirectory;
  BOOL(WINAPI * deletefunc)();
  BOOL isRelative = FALSE;

  attr = GetFileAttributes(lpTargetName);

  if(attr == INVALID_FILE_ATTRIBUTES)
    return FALSE;
  isDirectory = attr & FILE_ATTRIBUTE_DIRECTORY;
  deletefunc = isDirectory ? RemoveDirectory : DeleteFile;

  if(!AcquireSymlinkPriv(lpLinkName))
    return FALSE;

  if(*lpTargetName == '\\' || isalpha(*lpTargetName) && lpTargetName[1] == ':') {
    BOOL rv;
    _tcscpy(namebuf, _T("\\?\?\\"));

    if(lpTargetName[0] == '\\' && lpTargetName[1] == '\\') {
      rv = GetFullPathName(lpTargetName, sizeof(namebuf) / sizeof(namebuf[0]) - 6, namebuf + 6, NULL);

      if(!rv) {
        return FALSE;
      }
      _tcsncpy(namebuf + 4, _T("UNC\\"), 4);
    } else {
      rv = GetFullPathName(lpTargetName, sizeof(namebuf) / sizeof(namebuf[0]) - 4, namebuf + 4, NULL);

      if(!rv) {
        return FALSE;
      }
    }
  } else {
    LPCWSTR p = (LPCWSTR)lpTargetName;
    LPWSTR q = (LPWSTR)namebuf, root = (LPWSTR)namebuf;

    while(*p) {
      for(;;) {
        if(p[0] == L'.' && p[1] == L'.' && p[2] == L'\\') {
          if(q > root) {
            p += 3;
            q--;

            while(q > root && q[-1] != '\\')
              q--;
          } else {
            byte_copy(q, 3 * sizeof(WCHAR), p);
            q += 3;
            root += 3;
            p += 3;
          }
        } else if(p[0] == L'.' && p[1] == L'\\') {
          p += 2;
        } else {
          break;
        }
      }

      while(*p && (*q++ = *p++) != '\\')
        ;
    }

    *q = 0;
    isRelative = TRUE;
  }

  if(isDirectory) {
    if(!CreateDirectory(lpLinkName, lpsa))
      return FALSE;
    hFile = CreateFile(lpLinkName,
                       GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS,
                       NULL);
  } else {
    hFile = CreateFile(lpLinkName, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, lpsa, CREATE_NEW, 0, NULL);
  }

  if(hFile == INVALID_HANDLE_VALUE) {
    return FALSE;
  }

  {
    WCHAR lpTargetName_w[MAXIMUM_REPARSE_DATA_BUFFER_SIZE];
    WCHAR namebuf_w[MAXIMUM_REPARSE_DATA_BUFFER_SIZE];
#ifdef UNICODE
    lstrcpyn(lpTargetName_w, lpTargetName, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    lstrcpyn(namebuf_w, namebuf, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
#else
    MultiByteToWideChar(CP_ACP, 0, lpTargetName, -1, lpTargetName_w, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    MultiByteToWideChar(CP_ACP, 0, namebuf, -1, namebuf_w, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
#endif

    rdb.ReparseTag = IO_REPARSE_TAG_SYMLINK;
    rdb.Reserved = 0;

    rdb.SymbolicLinkReparseBuffer.PrintNameOffset = 0;
    rdb.SymbolicLinkReparseBuffer.PrintNameLength = wcslen(lpTargetName_w) * sizeof(WCHAR);

    byte_copy((char*)rdb.SymbolicLinkReparseBuffer.PathBuffer + rdb.SymbolicLinkReparseBuffer.PrintNameOffset,
              rdb.SymbolicLinkReparseBuffer.PrintNameLength,
              lpTargetName_w);

    rdb.SymbolicLinkReparseBuffer.SubstituteNameOffset =
        rdb.SymbolicLinkReparseBuffer.PrintNameOffset + rdb.SymbolicLinkReparseBuffer.PrintNameLength;
    rdb.SymbolicLinkReparseBuffer.SubstituteNameLength = wcslen(namebuf_w) * sizeof(WCHAR);

    byte_copy((char*)rdb.SymbolicLinkReparseBuffer.PathBuffer + rdb.SymbolicLinkReparseBuffer.SubstituteNameOffset,
              rdb.SymbolicLinkReparseBuffer.SubstituteNameLength,
              namebuf_w);

    rdb.SymbolicLinkReparseBuffer.Flags = isRelative ? 1 : 0;
    rdb.ReparseDataLength =
        12 + rdb.SymbolicLinkReparseBuffer.SubstituteNameOffset + rdb.SymbolicLinkReparseBuffer.SubstituteNameLength;
    cb = 8 + rdb.ReparseDataLength;

    if(!DeviceIoControl(hFile, FSCTL_SET_REPARSE_POINT, &rdb, cb, NULL, 0, &cb, NULL)) {
      CloseHandle(hFile);
      deletefunc(lpLinkName);
      return FALSE;
    }

    CloseHandle(hFile);
    return TRUE;
  }
}

static BOOL
CreateJunction(LPCTSTR lpLinkName, LPCTSTR lpTargetName, LPSECURITY_ATTRIBUTES lpsa) {
  REPARSE_DATA_BUFFER rdb;
  HANDLE hFile;
  TCHAR namebuf[MAX_PATH + 4];
  DWORD cb;
  DWORD attr;
  BOOL isDirectory;
  BOOL(WINAPI * deletefunc)();

  attr = GetFileAttributes(lpTargetName);

  if(attr == INVALID_FILE_ATTRIBUTES)
    return FALSE;
  isDirectory = attr & FILE_ATTRIBUTE_DIRECTORY;
  deletefunc = isDirectory ? RemoveDirectory : DeleteFile;

  _tcscpy(namebuf, _T("\\?\?\\"));

  if(!GetFullPathName(lpTargetName, sizeof(namebuf) / sizeof(namebuf[0]) - 4, namebuf + 4, NULL)) {
    return FALSE;
  }

#ifdef UNICODE
  if(!lstrcpyn(rdb.MountPointReparseBuffer.PathBuffer, namebuf, MAXIMUM_REPARSE_DATA_BUFFER_SIZE))
#else
  if(!MultiByteToWideChar(
         CP_ACP, 0, namebuf, -1, rdb.MountPointReparseBuffer.PathBuffer, MAXIMUM_REPARSE_DATA_BUFFER_SIZE))
#endif
  {
    return FALSE;
  }

  if(isDirectory) {
    if(!CreateDirectory(lpLinkName, lpsa))
      return FALSE;
    hFile = CreateFile(lpLinkName,
                       GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS,
                       NULL);
  } else {
    hFile = CreateFile(lpLinkName, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, lpsa, CREATE_NEW, 0, NULL);
  }

  if(hFile == INVALID_HANDLE_VALUE) {
    return FALSE;
  }

  rdb.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
  rdb.Reserved = 0;
  rdb.MountPointReparseBuffer.SubstituteNameOffset = 0;
  rdb.MountPointReparseBuffer.SubstituteNameLength = wcslen(rdb.MountPointReparseBuffer.PathBuffer) * 2;
  rdb.MountPointReparseBuffer.PrintNameOffset = rdb.MountPointReparseBuffer.SubstituteNameLength + 2;
  rdb.MountPointReparseBuffer.PrintNameLength = 0;
  byte_zero((char*)rdb.MountPointReparseBuffer.PathBuffer + rdb.MountPointReparseBuffer.SubstituteNameLength, 4);
  rdb.ReparseDataLength =
      8 + rdb.MountPointReparseBuffer.PrintNameOffset + rdb.MountPointReparseBuffer.PrintNameLength + 2;
  cb = 8 + rdb.ReparseDataLength;

  if(!DeviceIoControl(hFile, FSCTL_SET_REPARSE_POINT, &rdb, cb, NULL, 0, &cb, NULL)) {
    CloseHandle(hFile);
    deletefunc(lpLinkName);
    return FALSE;
  }

  CloseHandle(hFile);
  return TRUE;
}

int
link(const char* oldpath, const char* newpath) {
  return CreateJunction(newpath, oldpath, NULL);
}

int
symlink(const char* oldpath, const char* newpath) {
  return CreateSymlink(newpath, oldpath, NULL);
}
#endif /* WINDOWS */
=======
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
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
