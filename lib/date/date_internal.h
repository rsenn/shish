#ifndef DATE_INTERNAL_H
#define DATE_INTERNAL_H

#include "../date.h"

/* put v into the TZ environment variable and reread it, NULL removes TZ */
void date_tz_set(const char* v);

#endif
