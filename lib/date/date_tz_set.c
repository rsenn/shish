#include "date_internal.h"
#include "../windoze.h"
#include <stdlib.h>

#if WINDOWS_NATIVE
#include "../stralloc.h"
#endif

/* put v into the TZ environment variable and reread it, NULL removes TZ
 * ----------------------------------------------------------------------- */
void
date_tz_set(const char* v) {
#if WINDOWS_NATIVE
  stralloc sa;

  stralloc_init(&sa);
  stralloc_copys(&sa, "TZ=");
  stralloc_cats(&sa, v ? v : "");
  stralloc_nul(&sa);
  _putenv(sa.s);
  stralloc_free(&sa);
#else
  if(v)
    setenv("TZ", v, 1);
  else
    unsetenv("TZ");
#endif

  tzset();
}
