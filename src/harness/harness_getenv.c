#include "../harness.h"
#include "../shutil/shutil.h"

#ifdef HARNESS_REACTOR
#include <stdlib.h>

#include "../var.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"
#include "../../lib/str.h"

/* the value of shell variable name[0..len) (exported or not) as a malloc'd, NUL-terminated copy
 * to release with shutil_free, or 0 when it is unset or the name holds a NUL. */
SHUTIL_EXPORT
char*
harness_getenv(const char* name, size_t len) {
  stralloc n;
  const char* v;
  size_t vlen;
  char* r;

  harness_begin();

  if(byte_chr(name, len, '\0') != len)
    return 0;

  stralloc_init(&n);
  stralloc_catb(&n, name, len);
  stralloc_nul(&n);
  v = var_vdefault(n.s, 0, 0);
  stralloc_free(&n);

  if(!v)
    return 0;

  vlen = str_len(v);

  if(!(r = malloc(vlen + 1)))
    return 0;

  byte_copy(r, vlen, v);
  r[vlen] = 0;
  return r;
}
#endif
