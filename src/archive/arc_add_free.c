#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/stralloc.h"

void
arc_add_free(struct arc_add* add) {
  if(add->da)
    archive_read_free(add->da);

  add->da = NULL;
  stralloc_free(&add->src);
  stralloc_free(&add->tb);
  stralloc_free(&add->dirs);
  add->entry = NULL;
  add->open = 0;
}

#endif
