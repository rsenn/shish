#include "../filter.h"
#include "../../lib/open.h"
#include "../../lib/buffer.h"
#include "../../lib/windoze.h"
#if WINDOWS_NATIVE
#include <io.h>
#else
#include <unistd.h>
#endif

/* open a path for reading into buffer b: mmap when possible, else plain
 * read(2) over rbuf. 0 on success, -1 on error.
 * ----------------------------------------------------------------------- */
int
filter_open_file(buffer* b, char* rbuf, size_t rlen, const char* path) {
  int fd;

  /* one open() only: closing a fifo again would leave its writer without a reader */
  if((fd = open_read(path)) == -1)
    return -1;

  /* memory-map for throughput; a size of 0 is an empty file, or a device, fifo or
     /proc file that reports none (/dev/zero), and those need read(2) */
  if(buffer_mmapread_fd(b, fd) == 0 && b->n) {
    close(fd);
    b->fd = -1;
    return 0;
  }

  buffer_init(b, &buffer_op_read, fd, rbuf, rlen);
  return 0;
}
