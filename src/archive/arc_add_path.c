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

  if(add->deref)
    archive_read_disk_set_symlink_logical(add->da);
  else
    archive_read_disk_set_symlink_physical(add->da);

  if(add->one_fs)
    archive_read_disk_set_behavior(add->da, ARCHIVE_READDISK_NO_TRAVERSE_MOUNTS);

  if(archive_read_disk_set_standard_lookup(add->da) != ARCHIVE_OK || archive_read_disk_open(add->da, root) != ARCHIVE_OK) {
    add->err = archive_error_string(add->da);
    return -1;
  }

  add->root = root;
  add->open = 1;
  return 0;
}

#endif
