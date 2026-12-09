#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../../lib/str.h"

/* shutil_parse_ast_n() on a NUL-terminated source */
SHUTIL_EXPORT
char*
shutil_parse_ast(const char* src, int loc_mode) {
  return shutil_parse_ast_n(src, str_len(src), loc_mode);
}
#endif
