#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../archive.h"
#include "../../lib/stralloc.h"

/* closes and frees. safe on a closed arc_names. */
void
arc_names_close(struct arc_names* n)
{
  if(n->fd > 0) { /* 0 = never opened (zeroed struct) */
    close(n->fd);
    n->fd = -1;
  }
  stralloc_free(&n->cur);
  n->in = NULL;
  n->eof = 0;
}

#endif