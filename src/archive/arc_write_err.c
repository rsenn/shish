#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../fdtable.h"
#include "../../lib/buffer.h"

/* n bytes to the shell's stderr (fd 2 as redirected by 2>file), flushed */
int
arc_write_err(const char* s, size_t n) {
  buffer_put(fd_err->w, s, n);
  return buffer_flush(fd_err->w);
}

#endif
