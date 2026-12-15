#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>

void
arc_add_free(struct arc_add* add) {
  if(add->da)
    archive_read_free(add->da);

  add->da = NULL;
  add->entry = NULL;
  add->open = 0;
}

#endif
