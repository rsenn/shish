#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include "../../lib/stralloc.h"

void
arc_ext_free(struct arc_ext* ext) {
  if(ext->dw)
    archive_write_free(ext->dw);

  stralloc_free(&ext->pb);
  stralloc_free(&ext->nb);
  stralloc_free(&ext->xb);
  stralloc_free(&ext->tb);
  ext->dw = NULL;
  ext->open = 0;
}

#endif
