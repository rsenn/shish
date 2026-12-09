#include "../../lib/alloc.h"
#include "../source.h"
#include "../fdtable.h"
#include "../fd.h"
#include "../../lib/str.h"

size_t
fmt_location(char* buf, const struct location loc) {
  const char* name;
  size_t pos = 0;

  if((name = fdtable[-1]->name)) {
    pos += str_copy(buf, name);
    buf[pos++] = ':';
  }

  pos += fmt_loc(&buf[pos], &loc);
  buf[pos] = '\0';
  return pos;
}

const char*
location2str(const struct location loc) {
  const char* name = fdtable[-1]->name;
  char* buf = alloc((name ? str_len(name) : 0) + FMT_LOC + 2);

  if(buf)
    fmt_location(buf, loc);

  return buf;
}
