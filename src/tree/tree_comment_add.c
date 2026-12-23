#include "../tree.h"
#include "../../lib/alloc.h"

/* ----------------------------------------------------------------------- */
struct tree_comment*
tree_comment_add(struct tree_comments* c, const struct location* loc, const char* str, size_t len) {
  struct tree_comment* v;

  if(c->n == c->a) {
    size_t a = c->a ? c->a * 2 : 32;

    if(!(v = alloc_re(c->v, a * sizeof(*v))))
      return 0;

    c->v = v;
    c->a = a;
  }

  v = &c->v[c->n++];
  v->list = 0;
  v->index = 0;
  v->loc = *loc;
  v->str = str;
  v->len = len;
  v->placed = 0;
  return v;
}
