#ifndef TREE_SER_H
#define TREE_SER_H

#include "../lib/buffer.h"
#include "../lib/arena.h"
#include "tree.h"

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
  TREE_SER_ERR_MAGIC,
};

/* a blob starts with this magic. The NUL byte keeps it from being mistaken for
 * script text, so shish and shformat can tell a binary AST from a script. */
#define TREE_SER_MAGIC "\0AST\1"
#define TREE_SER_MAGIC_LEN 5

/* blob: magic, root_off, atom count, { len, bytes }..., node records; all ULEB128.
 * node: kind, flags, next, fields. a node reference is blob offset + 1, 0 = NULL */

/* Serialize AST rooted at root into out using uleb128 primitives.
 * Returns 1 on success, 0 on error. */
int tree_serialize(buffer*, const union node* root, unsigned int flags, int* err);

/* Deserialize into the arena; the blob is not referenced afterwards. The tree is
 * freed with the arena, never with tree_free(). The blob starts at the buffer's
 * cursor and ends at its fill; the buffer itself is left as it was.
 * Returns root node (or NULL on empty/error; check *err if provided). */
union node* tree_deserialize(arena*, buffer*, int* err);

/* 1 when the buffer's unread input starts with the magic; nothing is consumed.
 * Blocks like a read for the first TREE_SER_MAGIC_LEN bytes, so not for a terminal. */
int tree_sniff(buffer*);

/* Read the buffer to its end (feeding it as needed), then tree_deserialize() that.
 * Returns the root (NULL on empty/error; check *err if provided). */
union node* tree_load(arena*, buffer*, int* err);

#endif /* TREE_SER_H */
