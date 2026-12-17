#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/stralloc.h"
#include "../../lib/str.h"
#include "../../text/dfa.h"

static int
arc_xform_out(void* ctx, const char* s, size_t n) {
  return stralloc_catb(ctx, s, n) ? 0 : -1;
}

/* name through every transform in turn: the result in out when one matched, else name itself */
const char*
arc_xform_apply(struct arc_xform* x, stralloc* out, const char* name) {
  stralloc tmp = {0};
  const char* cur = name;
  size_t i;

  for(i = 0; i < x->n; i++) {
    struct arc_xform_item* it = &x->item[i];
    unsigned done = 0;

    tmp.len = 0;

    if(dfa_replace(&it->d, it->r, cur, str_len(cur), it->nth, it->global, arc_xform_out, &tmp, &done) != 0 || !done)
      continue;

    stralloc_nul(&tmp);
    out->len = 0;
    stralloc_catb(out, tmp.s, tmp.len);
    stralloc_nul(out);
    cur = out->s;
  }

  stralloc_free(&tmp);
  return cur;
}

#endif
