#ifndef TREE_SER_H
#define TREE_SER_H

#include "tree.h"
#include "../lib/arena.h"

/* Node presence / bitfield flags packed into a ULEB128 */
enum {
  NODE_F_BGND = 1u << 0,
  NODE_F_POSIX = 1u << 1,
  NODE_F_HAS_IN = 1u << 2,
  NODE_F_HAS_LOC = 1u << 3,
  NODE_F_HAS_VARN = 1u << 4,
  NODE_F_HAS_NAME = 1u << 5,
};

enum tree_ser_flags {
  TREE_SER_STRIP_LOC = 1u << 0,
};

enum tree_ser_err {
  TREE_SER_OK = 0,
  TREE_SER_ERR_OOM,
  TREE_SER_ERR_BOUNDS,
  TREE_SER_ERR_VARINT,
  TREE_SER_ERR_KIND,
  TREE_SER_ERR_CYCLE,
  TREE_SER_ERR_IO,
};

/* Serialize AST rooted at root into out using uleb128 primitives.
 * Returns 1 on success, 0 on error. */
int tree_serialize(buffer*, const union node* root, unsigned int flags, int* err);

/* Deserialize from (buf, len) into arena.
 * Returns root node (or NULL on empty/error; check *err if provided). */
union node* tree_deserialize(arena*, strview, int* err);

#endif /* TREE_SER_H */
