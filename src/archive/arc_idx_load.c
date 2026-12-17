#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>
#include <fcntl.h>
#include <unistd.h>

/* reads every header of the archive file at path into ix (the data is skipped).
 * 0 ok, -1 the archive cannot be read. a missing file is an empty index */
int
arc_idx_load(struct arc_idx* ix, const char* path) {
  struct arc_io io = {0};
  struct archive_entry* e;
  int fd = open(path, O_RDONLY), r;

  if(fd < 0)
    return 0;

  if(arc_io_open_read(&io, NULL, fd) != 0) {
    arc_io_close(&io);
    close(fd);
    return -1;
  }

  while((r = archive_read_next_header(io.ar, &e)) >= ARCHIVE_WARN && r != ARCHIVE_EOF)
    if(arc_idx_add(ix, archive_entry_pathname(e), archive_entry_mtime(e)) != 0) {
      r = ARCHIVE_FATAL;
      break;
    }

  arc_io_close(&io);
  close(fd);
  return r == ARCHIVE_EOF ? 0 : -1;
}

#endif
