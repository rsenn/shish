#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/byte.h"

/* the checks libarchive repeats under our own name test: nothing is written
 * through a symlink, below "..", or to an absolute path */
#define ARC_EXT_SECURE \
  (ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_SECURE_NOABSOLUTEPATHS)

int
arc_ext_init(struct arc_ext* ext, struct archive* ar, const char* base, int flags) {
  byte_zero(ext, sizeof(*ext));
  ext->ar = ar;
  ext->base = base;

  if(!(ext->dw = archive_write_disk_new()))
    return -1;

  archive_write_disk_set_options(ext->dw, (flags & ~ARC_EXT_NUMERIC) | ARC_EXT_SECURE);

  if(!(flags & ARC_EXT_NUMERIC))
    archive_write_disk_set_standard_lookup(ext->dw);

  return 0;
}

#endif
