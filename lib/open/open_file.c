#define _FILE_OFFSET_BITS 64
#include "../windoze.h"
#include "../open.h"
#include <fcntl.h>

#if !WINDOWS_NATIVE
#include <unistd.h>
#endif

/* set by the harness: sees every open the shell does for a user's file */
int (*open_hook)(const char* path, int flags, int mode);

/* the one place the shell opens a user's file; mode matters with O_CREAT only */
int
open_file(const char* path, int flags, int mode) {
  return open_hook ? open_hook(path, flags, mode) : open(path, flags, mode);
}
