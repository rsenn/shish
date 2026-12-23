#include "../tree_ser.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"

/* ----------------------------------------------------------------------- */
int
tree_magic(const char* x, size_t n) {
  return n >= TREE_SER_MAGIC_LEN && !byte_diff(x, TREE_SER_MAGIC_LEN - 1, TREE_SER_MAGIC) &&
         (x[TREE_SER_MAGIC_LEN - 1] == TREE_SER_MAGIC[TREE_SER_MAGIC_LEN - 1] || x[TREE_SER_MAGIC_LEN - 1] == TREE_SER_INLINE_VERSION ||
          x[TREE_SER_MAGIC_LEN - 1] == TREE_SER_STREAM_VERSION);
}

/* ----------------------------------------------------------------------- */
int
tree_sniff(buffer* b) {
  ssize_t n = buffer_prefetch(b, TREE_SER_MAGIC_LEN);

  return n > 0 && tree_magic(buffer_PEEK(b), n);
}

/* ----------------------------------------------------------------------- */
union node*
tree_load(arena* a, buffer* b, int* err) {
  stralloc blob;
  buffer mem;
  union node* root;

  stralloc_init(&blob);

  do {
    stralloc_catb(&blob, buffer_PEEK(b), buffer_LEN(b));
    buffer_SKIP(b, buffer_LEN(b));
  } while(buffer_feed(b) > 0);

  buffer_frombuf(&mem, blob.s, blob.len);
  root = tree_deserialize(a, &mem, NULL, NULL, err);
  stralloc_free(&blob);
  return root;
}
