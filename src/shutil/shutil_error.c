#include "shutil.h"

#ifdef SHUTIL_EXPORT
/* the last shutil_* call's syntax error as {"message":"..","line":N,"column":N}, or 0 when
 * that call succeeded. Static storage: valid until the next shutil_* call, never freed. */
SHUTIL_EXPORT
char*
shutil_error(void) {
  return shutil_err.len ? shutil_err.s : 0;
}
#endif
