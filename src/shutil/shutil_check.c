#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../../lib/str.h"

/* shutil_check_n() on NUL-terminated source and policy (policy may be 0) */
SHUTIL_EXPORT
char*
shutil_check(const char* src, const char* policy) {
  return shutil_check_n(src, str_len(src), policy, policy ? str_len(policy) : 0);
}
#endif
