#ifndef TREE_SER_H
#define TREE_SER_H

#include "../lib/buffer.h"
#include "../lib/stralloc.h"
#include "../lib/arena.h"
#include "tree.h"

/* a record starts with one ULEB128, kind | flags << TREE_SER_KIND_BITS, so one
 * flag fits in a single byte: the bits are ordered by how often they are set */
#define TREE_SER_KIND_BITS 7

enum {
  FLAG_LOC = 1u << 0,
  FLAG_NAME = 1u << 1,
  FLAG_WORD = 1u << 2,
  FLAG_WRAP = 1u << 3, /* a node around a branch: not part of the tree */
  FLAG_VARN = 1u << 4,
  FLAG_IN = 1u << 5,
  FLAG_BGND = 1u << 6,
  FLAG_POSIX = 1u << 7,
  FLAG_FALLTHRU = 1u << 8, /* case_item ending in ;& */
};

/* the first number of a comment, a record of a command list: that of a
 * simple_command with FLAG_WORD, which no simple_command has */
#define TREE_SER_COMMENT (FLAG_WORD << TREE_SER_KIND_BITS | N_SIMPLECMD)

/* every kind has to fit */
typedef char tree_ser_kinds_fit[A_VBITOR < (1 << TREE_SER_KIND_BITS) ? 1 : -1];

enum tree_ser_flags {
  TREE_SER_STRIP_LOC = 1u << 0,
  TREE_SER_INLINE = 1u << 1, /* strings in their records, no atom table */
  TREE_SER_STREAM = 1u << 2, /* one blob per top-level command, see below */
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
#define TREE_SER_MAGIC "\0AST\2"
#define TREE_SER_MAGIC_LEN 5
/* last magic byte of a blob with inline strings */
#define TREE_SER_INLINE_VERSION '\3'
/* last magic byte of a stream: "\0AST\4", then chunks, each a length (ULEB128)
 * and an inline-strings blob of one top-level command; a length of 0 ends it.
 * A chunk is complete in itself, so a reader can run it before the next one has
 * arrived. Comments are not written. */
#define TREE_SER_STREAM_VERSION '\4'

/* blob: magic, root_off, atom count, { len, bytes }..., lists; all ULEB128.
 *
 *   list: count, record...        (a single node is a list of one)
 *   record: kind | flags << 6, fields
 *   comment: TREE_SER_COMMENT, file, line, column, offset, text
 *            (file and text are string fields; counted in its list)
 *   with FLAG_LOC a location: file name (a string field), line, column, offset
 *
 * a union node member named "list", "cmds" or "body" is no reference: its
 * list sits in place, after the record's other fields, as count, record...
 * Branches follow their record as records, not references:
 *
 *   binary node (and, or, arithmetic)  left, right
 *   not, time                          pipeline
 *
 * A parameter_expansion or redirect with FLAG_WORD is followed by its word
 * record. A redirect word that is a bare chain of parts gets a FLAG_WRAP word.
 *
 * A case_clause is kind, flags, rdir, word record, count, item...
 * A case_item is kind, flags, count, pattern..., count, command...
 *
 * A pipeline is kind, flags, ncmd and then ncmd command records.
 *   while_clause, until_clause         test, then the cmds list
 *   if_clause                          a list: test, cmd0 and, with an else, cmd1
 *
 * A branch of no or several nodes is written as a list record with FLAG_WRAP.
 *
 * So do a simple command's lists, as one:
 *
 *   simple_command    vars, args and rdir together, told apart by kind:
 *                     assignment -> vars (a word in the tree), redirect -> rdir
 *
 * a string field is an index into the atom table; "\0AST\3" blobs have no
 * table (no atom count either) and hold { len, bytes } in the field
 * a reference is the offset of an earlier list + 1, counted from the end of
 * the magic; 0 = NULL */

/* Serialize AST rooted at root into out using uleb128 primitives. file is the
 * name of the script, stored with every location (NULL: none). comments may
 * be NULL; the placed ones are written into their lists.
 * Returns 1 on success, 0 on error. */
int tree_serialize(buffer*, const union node* root, unsigned int flags, const char* file, const struct tree_comments* comments, int* err);

/* Deserialize into the arena; the blob is not referenced afterwards. The tree is
 * freed with the arena, never with tree_free(). The blob starts at the buffer's
 * cursor and ends at its fill; the buffer itself is left as it was.
 * Returns root node (or NULL on empty/error; check *err if provided).
 * *file, if asked for, is the script name of the locations, or NULL. The
 * comments are appended to *comments (NULL: skipped), their text in the arena. */
union node* tree_deserialize(arena*, buffer*, const char** file, struct tree_comments* comments, int* err);

/* 1 when x starts with the magic of any version */
int tree_magic(const char* x, size_t n);

/* 1 when the buffer's unread input starts with the magic; nothing is consumed.
 * Blocks like a read for the first TREE_SER_MAGIC_LEN bytes, so not for a terminal. */
int tree_sniff(buffer*);

/* 1 when the buffer's unread input starts with the stream magic, which is then
 * consumed; call tree_chunk() for the rest. 0: nothing consumed. */
int tree_stream(buffer*);

/* The next chunk of a stream, read from b into the arena (sa is scratch space,
 * reused from call to call). Returns the command; NULL with *err == TREE_SER_OK
 * at the end marker, NULL with *err set on a bad or truncated chunk. */
union node* tree_chunk(arena*, buffer* b, stralloc* sa, struct tree_comments* comments, int* err);

/* Read the buffer to its end (feeding it as needed), then tree_deserialize() that.
 * Returns the root (NULL on empty/error; check *err if provided). */
union node* tree_load(arena*, buffer*, int* err);

#endif /* TREE_SER_H */
