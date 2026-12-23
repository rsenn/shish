#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../../lib/str.h"

/* formats shell source text (NUL-terminated), returning the reformatted
 * script, or 0 on a syntax error (details: shutil_error()). */
SHUTIL_EXPORT
char*
shutil_format(const char* src) {
  return shutil_format_n(src, str_len(src));
}
#endif
