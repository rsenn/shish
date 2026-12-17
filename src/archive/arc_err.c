#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <unistd.h>
#include "../../lib/byte.h"
#include "../../lib/str.h"

int
arc_err(int* status, int level, const char* who, const char* name, const char* msg) {
  char buf[1024];
  const char* part[3];
  size_t pos = 0, i;

  part[0] = who;
  part[1] = name;
  part[2] = msg;

  for(i = 0; i < 3; i++) {
    size_t n, sep = pos ? 2 : 0;

    if(!part[i])
      continue;

    if(sep + 1 > sizeof(buf) - 1 - pos) /* no room left, keep the newline */
      break;

    n = str_len(part[i]);

    if(n > sizeof(buf) - 2 - pos - sep)
      n = sizeof(buf) - 2 - pos - sep;

    if(sep) {
      buf[pos++] = ':';
      buf[pos++] = ' ';
    }

    byte_copy(buf + pos, n, part[i]);
    pos += n;
  }

  buf[pos++] = '\n';

  if(write(STDERR_FILENO, buf, pos) < 0) {
    /* nowhere left to report it */
  }

  if(level > *status)
    *status = level;

  return level;
}

#endif
