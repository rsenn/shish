#include "date_internal.h"
#include "../alloc.h"
#include <stdlib.h>

/* libc's localtime() and mktime() read TZ from the process environment.
 * returns the previous value for date_tz_leave(), NULL if TZ was not set
 * ----------------------------------------------------------------------- */
char*
date_tz_enter(const char* tz) {
  char* old = getenv("TZ") ? str_dup(getenv("TZ")) : 0;

  date_tz_set(tz);
  return old;
}
