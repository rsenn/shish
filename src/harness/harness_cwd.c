#include "../harness.h"
#include "../shutil/shutil.h"

#ifdef HARNESS_REACTOR
#include <stdlib.h>

#include "../sh.h"
#include "../../lib/byte.h"

/* the shell's current directory as a malloc'd, NUL-terminated copy to release with shutil_free */
SHUTIL_EXPORT
char*
harness_cwd(void) {
  char* r;

  harness_begin();

  if(!(r = malloc(sh->cwd.len + 1)))
    return 0;

  byte_copy(r, sh->cwd.len, sh->cwd.s);
  r[sh->cwd.len] = 0;
  return r;
}
#endif
