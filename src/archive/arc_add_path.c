#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>

int
arc_add_path(struct arc_add* add, const char* root) {
  arc_add_free(add);

  if(!(add->da = archive_read_disk_new())) {
    add->err = "out of memory";
    return -1;
  }

  if(archive_read_disk_set_standard_lookup(add->da) != ARCHIVE_OK || archive_read_disk_open(add->da, root) != ARCHIVE_OK) {
    add->err = archive_error_string(add->da);
    return -1;
  }

  add->root = root;
  add->open = 1;
  return 0;
}

#endif
