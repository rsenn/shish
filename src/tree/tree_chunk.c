#include "../tree_ser.h"
#include "../../lib/scan.h"
#include "../../lib/uint64.h"

/* the next chunk of a stream: its length, then that many bytes, which are an
 * inline-strings blob. A chunk may be longer than the buffer holds, so it is
 * gathered in sa first.
 *
 *   arena*       a         the command is built here
 *   buffer*      b         the stream, after the magic or the last chunk
 *   stralloc*    sa        scratch: the bytes of the chunk
 *   int*         err       TREE_SER_OK and NULL returned: the end marker
 * ----------------------------------------------------------------------- */
union node*
tree_chunk(arena* a, buffer* b, stralloc* sa, struct tree_comments* comments, int* err) {
  uint64 len = 0;
  union node* root = NULL;
  int e = TREE_SER_OK;

  /* the scan only sees what is buffered: wait for one more byte until it parses */
  while(!buffer_getuleb128(b, &len)) {
    size_t have = buffer_LEN(b);

    if(buffer_prefetch(b, have + 1) <= (int)have) {
      e = TREE_SER_ERR_VARINT;
      break;
    }
  }

  if(!e && len) {
    sa->len = 0;

    while(sa->len < len) {
      size_t n = buffer_LEN(b);

      if(!n) {
        if(buffer_feed(b) > 0)
          continue;

        e = TREE_SER_ERR_BOUNDS;
        break;
      }

      if(n > len - sa->len)
        n = len - sa->len;

      if(!stralloc_catb(sa, buffer_PEEK(b), n)) {
        e = TREE_SER_ERR_OOM;
        break;
      }

      buffer_SKIP(b, n);
    }

    /* a chunk is a plain inline blob: no stream inside a stream */
    if(!e && (sa->len < TREE_SER_MAGIC_LEN || !tree_magic(sa->s, sa->len) || sa->s[TREE_SER_MAGIC_LEN - 1] != TREE_SER_INLINE_VERSION))
      e = TREE_SER_ERR_MAGIC;

    if(!e) {
      buffer mem;

      buffer_frombuf(&mem, sa->s, sa->len);
      root = tree_deserialize(a, &mem, NULL, comments, &e);

      if(!e && !root)
        e = TREE_SER_ERR_BOUNDS;
    }
  }

  if(err)
    *err = e;

  return e ? NULL : root;
}
