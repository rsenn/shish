#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/scan.h"
#include "../../lib/stralloc.h"
#include "../../lib/str.h"
#include "../../text/dfa.h"

/* the text up to the next unescaped delim, "\delim" becoming delim. NULL: no closing delim */
static const char*
arc_xform_part(const char* p, char delim, stralloc* out) {
  out->len = 0;

  for(; *p; p++) {
    if(*p == delim)
      return p;

    if(*p == '\\' && p[1] == delim) {
      p++;
    } else if(*p == '\\' && p[1]) {
      stralloc_catc(out, *p++);
    }

    stralloc_catc(out, *p);
  }

  return NULL;
}

/* one s/re/repl/flags, *end after it (at the ';' that follows or at the NUL) */
static int
arc_xform_one(struct arc_xform* x, const char* expr, const char** err, const char** end) {
  stralloc re = {0}, rp = {0};
  struct arc_xform_item* it;
  unsigned flags = 0;
  const char* p = expr;
  char delim;
  int r = -1;

  *err = "Invalid transform expression";

  if(p[0] != 's' || !(delim = p[1]))
    return -1;

  if(!(p = arc_xform_part(p + 2, delim, &re)) || !(p = arc_xform_part(p + 1, delim, &rp)))
    goto out;

  if(x->n == x->cap) {
    size_t ncap = x->cap ? x->cap * 2 : 4;
    struct arc_xform_item* ni = alloc_zero(ncap * sizeof(*ni));

    if(!ni) {
      *err = "out of memory";
      goto out;
    }

    if(x->n)
      byte_copy(ni, x->n * sizeof(*ni), x->item);

    alloc_free(x->item);
    x->item = ni;
    x->cap = ncap;
  }

  it = &x->item[x->n];
  it->nth = 1;

  for(p++; *p && *p != ';' && *p != '\n'; p++) { /* flags: g i x N; s r h H S R say which names and are accepted */
    if(*p == 'g') {
      it->global = 1;
    } else if(*p == 'i') {
      flags |= DFA_ICASE;
    } else if(*p == 'x') {
      flags |= DFA_ERE;
    } else if(*p >= '0' && *p <= '9') {
      unsigned u = 0;

      p += scan_uint(p, &u) - 1;
      it->nth = u ? u : 1;
    } else if(!"srhHSR"[str_chr("srhHSR", *p)]) {
      goto out;
    }
  }

  stralloc_nul(&re);
  stralloc_nul(&rp);

  if(dfa_compile(&it->d, re.s, re.len, flags) != DFA_OK) {
    *err = "Invalid regular expression in the transform";
    goto out;
  }

  if(dfa_repl_compile(&it->r, rp.s, rp.len, DFA_REPL_BACKREF) != DFA_OK) {
    dfa_free(&it->d);
    goto out;
  }

  x->n++;
  *end = p;
  r = 0;

out:
  stralloc_free(&re);
  stralloc_free(&rp);
  return r;
}

/* "s/a/b/;s/c/d/" is two transforms, in order */
int
arc_xform_add(struct arc_xform* x, const char* expr, const char** err) {
  const char* end;

  for(;;) {
    if(arc_xform_one(x, expr, err, &end) != 0)
      return -1;

    if(!*end)
      return 0;

    expr = end + 1;
  }
}

#endif
