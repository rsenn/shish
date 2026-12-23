#include "../harness.h"

#ifdef HARNESS_MODE
#include "../../lib/str.h"
#include "../../lib/stralloc.h"

/* events wait here for the next harness prompt; past the cap the rest is only counted */
#define HARNESS_EVENTS_MAX 65536

static stralloc harness_events;
static unsigned long harness_dropped;

/* one open the IO trap saw: "event open PATH MODE allow|deny" */
void
harness_event(const char* path, const char* mode, int deny) {
  if(harness_events.len + str_len(path) + 40 > HARNESS_EVENTS_MAX) {
    harness_dropped++;
    return;
  }

  stralloc_cats(&harness_events, "event open ");
  stralloc_cats(&harness_events, path);
  stralloc_catc(&harness_events, ' ');
  stralloc_cats(&harness_events, mode);
  stralloc_cats(&harness_events, deny ? " deny\n" : " allow\n");
}

/* the queue to send now (NUL-terminated), emptied; NULL when there is nothing */
const char*
harness_event_take(size_t* len) {
  static stralloc out;

  stralloc_zero(&out);

  if(harness_dropped) {
    stralloc_cats(&out, "event dropped ");
    stralloc_catulong(&out, harness_dropped);
    stralloc_catc(&out, '\n');
    harness_dropped = 0;
  }

  stralloc_cat(&out, &harness_events);
  stralloc_zero(&harness_events);

  if(!out.len)
    return 0;

  stralloc_0(&out);
  *len = out.len - 1;
  return out.s;
}
#endif
