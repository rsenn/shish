#include "../tree_ser.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"

/* ----------------------------------------------------------------------- */
int
tree_sniff(buffer* b) {
  return buffer_prefetch(b, TREE_SER_MAGIC_LEN) >= TREE_SER_MAGIC_LEN && !byte_diff(buffer_PEEK(b), TREE_SER_MAGIC_LEN, TREE_SER_MAGIC);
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
  root = tree_deserialize(a, &mem, err);
  stralloc_free(&blob);
  return root;
}
