#include "../bool.h"
#include "../buffer.h"
#include "../alloc.h"

ssize_t
buffer_putfmt(buffer* b, void* fmt_fn, intptr_t val) {
  size_t (*fn)(char*, intptr_t) = fmt_fn, n = fn(NULL, val), r;
  char tmp[64], *ptr = b && buffer_LEN(b) >= n ? buffer_PEEK(b) : n > sizeof(tmp) ? alloc(n) : tmp;

  if((r = fn(ptr, val)) > n)
    goto fail;

  bool inb = b && buffer_WITHIN(b, ptr);
  ssize_t ret = !inb && b && buffer_put(b, ptr, r) < 0 ? -1 : (ssize_t)r;

fail:
  if(ptr && ptr != tmp && !inb)
    alloc_free(ptr);

  return ret;
}