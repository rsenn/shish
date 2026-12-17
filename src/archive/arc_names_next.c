#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../archive.h"
#include "../../lib/stralloc.h"
#include "../../lib/byte.h"
#include "../filter.h"

/* the unread bytes of the list: *w points at them, 0 at the end, -1 on error */
static ssize_t
arc_names_peek(struct arc_names* n, const char** w) {
  if(n->in)
    return filter_in_peek(n->in, w);

  if(n->pos == n->end) {
    ssize_t r = read(n->fd, n->buf, sizeof(n->buf));

    if(r <= 0)
      return r;

    n->pos = 0;
    n->end = (size_t)r;
  }

  *w = n->buf + n->pos;
  return (ssize_t)(n->end - n->pos);
}

/* returns 1 with the next non-empty name in *p (length in *len), 0 at end, -1 on error.
 * the pointer is valid until the next arc_names_next or arc_names_close. */
int
arc_names_next(struct arc_names* n, const char** p, size_t* len) {
  char delim = n->nul ? '\0' : '\n';
  const char* w;
  ssize_t r;

  n->cur.len = 0;

  while(!n->eof) {
    size_t i;

    if((r = arc_names_peek(n, &w)) <= 0) {
      n->eof = 1;

      if(r < 0)
        return -1;

      break;
    }

    i = byte_chr(w, (size_t)r, delim);
    stralloc_catb(&n->cur, w, i);

    if(n->in)
      filter_in_skip(n->in, i < (size_t)r ? i + 1 : i);
    else
      n->pos += i < (size_t)r ? i + 1 : i;

    if(i < (size_t)r && n->cur.len)
      goto done;

    if(i < (size_t)r) /* empty line */
      n->cur.len = 0;
  }

  if(!n->cur.len)
    return 0;

done:
  stralloc_nul(&n->cur);
  *p = n->cur.s;
  *len = n->cur.len;
  return 1;
}

#endif
