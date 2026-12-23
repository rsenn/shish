#include "../bool.h"
#include "../buffer.h"
#include "../alloc.h"

ssize_t
buffer_putfmtb(buffer* b, size_t cap, void* fmt_fn, intptr_t val) {
  size_t (*fn)(char*, intptr_t) = fmt_fn, n = cap, r;
  char tmp[64], *x = b && buffer_LEN(b) >= n ? buffer_PEEK(b) : n > sizeof(tmp) ? alloc(n) : tmp;
  bool inb = b && buffer_WITHIN(b, x);
  ssize_t ret = -1;

  if(inb && buffer_LEN(b) > n)
    n = buffer_LEN(b);

  if((r = fn(x, val)) > n)
    goto fail;

  ret = !inb && b && buffer_put(b, x, r) < 0 ? -1 : (ssize_t)r;

  if(inb)
    buffer_SEEK(b, r);

fail:
  if(x && x != tmp && !inb)
    alloc_free(x);

  return ret;
}