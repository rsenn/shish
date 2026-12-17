#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../text/dfa.h"

void
arc_xform_free(struct arc_xform* x) {
  size_t i;

  for(i = 0; i < x->n; i++) {
    dfa_free(&x->item[i].d);
    dfa_repl_free(x->item[i].r);
  }

  alloc_free(x->item);
  byte_zero(x, sizeof(*x));
}

#endif
