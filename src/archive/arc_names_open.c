#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../archive.h"
#include "../../lib/stralloc.h"
#include "../../lib/open.h"
#include "../filter.h"

/* opens a name list from in (upstream, chain), path (file), or both (path overrides in when not NULL).
 * path "-" means the filter input (stdin/upstream). 0 ok, -1 failed. */
int
arc_names_open(struct arc_names* n, struct filter_in* in, const char* path, int nul)
{
  n->in = NULL;
  n->fd = -1;
  n->nul = nul ? 1 : 0;
  n->eof = 0;
  n->pos = n->end = 0;
  stralloc_init(&n->cur);

  if(path) {
    if(path[0] == '-' && path[1] == '\0') {
      n->in = in;
    } else {
      n->fd = open_read(path);
      if(n->fd < 0)
        return -1;
    }
  } else {
    n->in = in;
  }

  return 0;
}

#endif