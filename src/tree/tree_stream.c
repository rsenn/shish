#include "../tree_ser.h"

/* 1 and the magic consumed when the unread input is a stream, else 0.
 * ----------------------------------------------------------------------- */
int
tree_stream(buffer* b) {
  if(!tree_sniff(b) || buffer_PEEK(b)[TREE_SER_MAGIC_LEN - 1] != TREE_SER_STREAM_VERSION)
    return 0;

  buffer_SKIP(b, TREE_SER_MAGIC_LEN);
  return 1;
}
