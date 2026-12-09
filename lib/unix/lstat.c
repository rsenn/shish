#include "../windoze.h"

#if WINDOWS_NATIVE
#include <sys/stat.h>
#include "../unix.h"
<<<<<<< HEAD
=======
#include "../byte.h"
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

/* stat(), then patch st_mode's type bits to S_IFLNK if the path is a
 * reparse-point symlink -- stat() itself always follows the link, so
 * without this, callers see the link's target and never the link. */
int
lstat(const char* path, struct stat* buf) {
  int ret = stat(path, buf);

<<<<<<< HEAD
  if(ret == 0 && is_symlink(path))
    buf->st_mode = (buf->st_mode & ~S_IFMT) | S_IFLNK;

=======
  if(!is_symlink(path))
    return ret;

  /* a dangling link: stat() failed, so describe the link itself */
  if(ret != 0) {
    char tmp[4096];

    byte_zero(buf, sizeof(*buf));
    buf->st_size = readlink(path, tmp, sizeof(tmp));
    buf->st_nlink = 1;
    ret = 0;
  }

  buf->st_mode = (buf->st_mode & ~S_IFMT) | S_IFLNK;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  return ret;
}
#endif
