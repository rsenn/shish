#include "date_internal.h"
#include "../alloc.h"

/* restore and free what date_tz_enter() returned
 * ----------------------------------------------------------------------- */
void
date_tz_leave(char* old) {
  date_tz_set(old);

  if(old)
    alloc_free(old);
}
