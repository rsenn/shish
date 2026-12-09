#include "../windoze.h"
#include "../typedefs.h"

#if WINDOWS_NATIVE
#include "../ioctlcmd.h"
#include <errno.h>
#include <windows.h>
#include <winioctl.h>
#include "../unix.h"

#ifndef FILE_FLAG_OPEN_REPARSE_POINT
#define FILE_FLAG_OPEN_REPARSE_POINT 0x200000
#endif

/* reads the reparse point of a path, without following it.
 * returns its tag, or 0 when the path is no reparse point. */
static DWORD
get_reparse_data(const char* path, union REPARSE_DATA_BUFFER_UNION* u) {
  wchar_t w[MAX_PATH * 2];
  HANDLE h;
  DWORD len, attr, tag = 0;

  if(wide_from_utf8(path, w, MAX_PATH * 2) < 0)
    return 0;

  attr = GetFileAttributesW(w);

  if(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT))
    return 0;

<<<<<<< HEAD
  hFile = CreateFile(LinkPath, 0, 0, 0, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, 0);
=======
  h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING,
                  FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, 0);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

  if(h == INVALID_HANDLE_VALUE)
    return 0;

  if(DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, 0, 0, &u->iobuf, sizeof(*u), &len, 0))
    tag = u->iobuf.ReparseTag;

<<<<<<< HEAD
    CloseHandle(hFile);
    return FALSE;
  }

  CloseHandle(hFile);

  if(u->iobuf.ReparseTag != IO_REPARSE_TAG_MOUNT_POINT && u->iobuf.ReparseTag != IO_REPARSE_TAG_SYMLINK) {
    return FALSE;
  }

  return TRUE;
=======
  CloseHandle(h);
  return tag == IO_REPARSE_TAG_MOUNT_POINT || tag == IO_REPARSE_TAG_SYMLINK ? tag : 0;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
}

/* readlink(2) for symlinks and junctions.
 *
 *   const char*  path  the link
 *   char*        buf   receives the target as UTF-8, not NUL-terminated
 *   size_t       max   size of buf
 * returns the byte count stored, or -1 with errno set (EINVAL: not a link).
 *
 * The NT namespace prefix is dropped: "\??\C:\x" -> "C:\x",
 * "\??\UNC\h\s" -> "\\h\s".
 * ----------------------------------------------------------------------- */
ssize_t
readlink(const char* path, char* buf, size_t max) {
  union REPARSE_DATA_BUFFER_UNION u;
<<<<<<< HEAD
  wchar_t* wbuf = 0;
  unsigned int len, wlen;
=======
  wchar_t* w;
  int wlen, n;
  DWORD tag = get_reparse_data(path, &u);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

  if(tag == IO_REPARSE_TAG_SYMLINK) {
    w = u.iobuf.SymbolicLinkReparseBuffer.PathBuffer + u.iobuf.SymbolicLinkReparseBuffer.SubstituteNameOffset / sizeof(wchar_t);
    wlen = u.iobuf.SymbolicLinkReparseBuffer.SubstituteNameLength / sizeof(wchar_t);
  } else if(tag == IO_REPARSE_TAG_MOUNT_POINT) {
    w = u.iobuf.MountPointReparseBuffer.PathBuffer + u.iobuf.MountPointReparseBuffer.SubstituteNameOffset / sizeof(wchar_t);
    wlen = u.iobuf.MountPointReparseBuffer.SubstituteNameLength / sizeof(wchar_t);
  } else {
    errno = EINVAL;
    return -1;
  }

  if(wlen >= 8 && !wcsncmp(w, L"\\??\\UNC\\", 8)) {
    w += 6;
    wlen -= 6;
    *w = L'\\'; /* "\??\UNC\h" -> "\\h" */
  } else if(wlen >= 4 && !wcsncmp(w, L"\\??\\", 4)) {
    w += 4;
    wlen -= 4;
  }

  if(max == 0 || wlen == 0)
    return 0;

<<<<<<< HEAD
  if(maxlen == 0)
    return 0;

  /* whole characters only, leaving room for the terminator */
  len = (unsigned int)u8fromu16(buf, maxlen - 1, (const unsigned short*)wbuf, wlen, NULL);
  buf[len] = '\0';
  return len;
}
#endif

static DWORD
reparse_tag(const char* LinkPath) {
  union REPARSE_DATA_BUFFER_UNION u;

  if(!get_reparse_data(LinkPath, &u)) {
    return 0;
  }

  return u.iobuf.ReparseTag;
=======
  /* WC_ERR_INVALID_CHARS is not wanted: a lone surrogate must not fail the call */
  n = WideCharToMultiByte(CP_UTF8, 0, w, wlen, buf, (int)max, 0, 0);

  if(n == 0) {
    /* output too small: convert into a scratch buffer and truncate */
    char tmp[MAX_PATH * 4];

    n = WideCharToMultiByte(CP_UTF8, 0, w, wlen, tmp, sizeof(tmp), 0, 0);

    if(n == 0) {
      errno = ENAMETOOLONG;
      return -1;
    }

    n = (int)max < n ? (int)max : n;
    CopyMemory(buf, tmp, n);
  }

  return n;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
}

int
is_symlink(const char* path) {
  union REPARSE_DATA_BUFFER_UNION u;

  return get_reparse_data(path, &u) == IO_REPARSE_TAG_SYMLINK;
}

char
is_junction(const char* path) {
  union REPARSE_DATA_BUFFER_UNION u;

  return get_reparse_data(path, &u) == IO_REPARSE_TAG_MOUNT_POINT;
}

#endif /* WINDOWS */
