#include "../fd.h"
#include "../source.h"

/* source_buffer() for a file. Returns fd_mmap()'s status, the frame is pushed
 * either way: leave it with source_popfd().
 * ----------------------------------------------------------------------- */
int
source_file(struct source* s, struct fd* d, const char* path) {
  fd_push(d, STDSRC_FILENO, FD_READ);
  source_push(s);
  s->fd = d;
  return fd_mmap(d, path);
}
