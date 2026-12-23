#include "../buffer.h"
#include "../alloc.h"

ssize_t
buffer_putfmtn(buffer* b, void* fmt_fn, intptr_t val) {
  size_t r, (*fn)(char*, size_t, intptr_t) = fmt_fn, n = b ? buffer_HEADROOM(b) : 0;

  if((r = fn(b ? buffer_PEEK(b) : NULL, n, val)) > n) {
    ssize_t ret;
    char* tmp = NULL;

    if(b && !(tmp = alloc((n = r))))
      return -1;

    r = fn(tmp, n, val);
    ret = b && buffer_put(b, tmp, r) < 0 ? -1 : (ssize_t)r;

    if(tmp)
      alloc_free(tmp);

    return ret;
  }

  if(b)
    buffer_GROW(b, r);

  return (ssize_t)r;
}