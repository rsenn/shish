#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>

int
arc_ext_data(struct arc_ext* ext) {
  const void* buf;
  size_t n;
  la_int64_t off;
  int r;

  ext->err = ext->warn = NULL;

  if((r = archive_read_data_block(ext->ar, &buf, &n, &off)) == ARCHIVE_OK) {
    if(archive_write_data_block(ext->dw, buf, n, off) < ARCHIVE_WARN) {
      ext->err = archive_error_string(ext->dw);
      ext->open = 0;
      archive_read_data_skip(ext->ar);
      return 0;
    }

    return 1;
  }

  ext->open = 0;

  if(r != ARCHIVE_EOF)
    ext->err = archive_error_string(ext->ar);
  else if(archive_write_finish_entry(ext->dw) < ARCHIVE_WARN)
    ext->err = archive_error_string(ext->dw);

  return 0;
}

#endif
