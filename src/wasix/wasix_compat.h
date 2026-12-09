#ifndef WASIX_COMPAT_H
#define WASIX_COMPAT_H

/* wasix-libc declares no setpriority(), fchdir() or mknod(): fail the way a kernel without them does.
 * Force-included on WASIX builds only (see cmake/Checks.cmake).
 * ----------------------------------------------------------------------- */
#include <errno.h>

#include <sys/types.h>

#define PRIO_PROCESS 0

static inline int
fchdir(int fd) {
  (void)fd;
  errno = ENOSYS;
  return -1;
}

static inline int
mknod(const char* path, mode_t mode, dev_t dev) {
  (void)path, (void)mode, (void)dev;
  errno = ENOSYS;
  return -1;
}

static inline int
setpriority(int which, unsigned who, int prio) {
  (void)which, (void)who, (void)prio;
  errno = ENOSYS;
  return -1;
}

#endif
