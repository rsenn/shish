#include "../tree.h"
#include "../tree_ser.h"
#include "../features.h"
#include "../../lib/alloc.h"
#include "../../lib/arena.h"
#include "../../lib/buffer.h"
#include "../../lib/byte.h"
#include "../../lib/uint64.h"
#include "../../lib/scan.h"
#include "../../lib/strview.h"

typedef struct {
  buffer in;
  arena* ar;
  strview* atoms; /* NUL-terminated copies in ar */
  size_t atom_count;
  size_t limit; /* a reference must point below this: no cycles */
  size_t nodes; /* nodes still allowed: bounds what shared lists expand to */
  unsigned inline_strings : 1;
  const char* file; /* of the first location read */
  struct tree_comments* comments;
  enum tree_ser_err err;
} serialization;

static union node* read_node(serialization* ser);

/* the list at the cursor: count, records; linked through .next */
static struct tree_comment* read_comment(serialization* ser);

static union node*
read_list(serialization* ser) {
  union node *first = NULL, *prev = NULL, *n;
  uint64 count = 0, head;
  size_t index = 0, from = ser->comments ? ser->comments->n : 0, i;

  if(!buffer_getuleb128(&ser->in, &count))
    ser->err = TREE_SER_ERR_VARINT;

  while(!ser->err && count--) {
    size_t at = ser->in.p;

    if(buffer_getuleb128(&ser->in, &head) && head == TREE_SER_COMMENT) {
      struct tree_comment* c = read_comment(ser);

      if(c) {
        c->index = index;
        c->placed = 1;
      }

      continue;
    }

    ser->in.p = at;

    if(!(n = read_node(ser)))
      break;

    if(!prev)
      first = n;
    else if(prev->id == N_FUNCTION)
      prev->nfunc.next = (struct nfunc*)n;
    else
      prev->next = n;

    prev = n;
    index++;
  }

  /* the comments of this list, not of those inside it, which have one already */
  for(i = from; ser->comments && i < ser->comments->n; i++)
    if(!ser->comments->v[i].list && ser->comments->v[i].placed == 1)
      ser->comments->v[i].list = first;

  return first;
}

/* the list referred to by biased_off; restores cursor and limit */
static union node*
deserialize(serialization* ser, uint64 biased_off) {
  size_t save = ser->in.p, limit = ser->limit;
  union node* n;

  /* 0 is the sentinel for a NULL node pointer. */
  if(biased_off == 0 || ser->err)
    return NULL;

  if(biased_off - 1 >= limit) {
    ser->err = TREE_SER_ERR_BOUNDS;
    return NULL;
  }

  ser->limit = ser->in.p = (size_t)(biased_off - 1);
  n = read_list(ser);
  ser->in.p = save;
  ser->limit = limit;
  return n;
}

/* the record at the cursor, without the list or word node the writer put around it */
static union node*
read_branch(serialization* ser) {
  size_t start = ser->in.p;
  uint64 head = 0;
  uint64 kind, flags;
  union node* n;

  buffer_getuleb128(&ser->in, &head);
  kind = head & ((1 << TREE_SER_KIND_BITS) - 1);
  flags = head >> TREE_SER_KIND_BITS;
  ser->in.p = start;
  n = read_node(ser);

  if(!n || !(flags & FLAG_WRAP))
    return n;

  return kind == N_LIST ? n->nlist.cmds : kind == N_ARG ? n->narg.list : n;
}

/* the string field at the cursor, NUL-terminated in the arena */
static int
string(serialization* ser, strview* sv) {
  uint64 v = 0;

  if(!buffer_getuleb128(&ser->in, &v) || v >= (ser->inline_strings ? buffer_LEN(&ser->in) + 1 : ser->atom_count)) {
    ser->err = TREE_SER_ERR_BOUNDS;
    return 0;
  }

  if(!ser->inline_strings) {
    *sv = ser->atoms[v];
    return 1;
  }

  if(!(sv->str = arena_strndup(ser->ar, buffer_PEEK(&ser->in), (size_t)v))) {
    ser->err = TREE_SER_ERR_OOM;
    return 0;
  }

  sv->len = (size_t)v;
  buffer_SKIP(&ser->in, (size_t)v);
  return 1;
}

/* file, line, column, offset. The file name is the same in all of them */
static int
location(serialization* ser, struct location* loc) {
  uint64 v = 0, line = 0, col = 0, off = 0;
  size_t start = ser->in.p;

  if(!ser->file) {
    strview sv;

    if(!string(ser, &sv))
      return 0;

    ser->file = sv.str;
  } else if(!buffer_getuleb128(&ser->in, &v) || (ser->inline_strings && v > buffer_LEN(&ser->in))) {
    ser->in.p = start;
    ser->err = TREE_SER_ERR_BOUNDS;
    return 0;
  } else if(ser->inline_strings) {
    buffer_SKIP(&ser->in, (size_t)v);
  }

  if(!buffer_getuleb128(&ser->in, &line) || !buffer_getuleb128(&ser->in, &col) || !buffer_getuleb128(&ser->in, &off)) {
    ser->err = TREE_SER_ERR_VARINT;
    return 0;
  }

  *loc = (struct location){line, col, off};
  return 1;
}

/* a comment record; returns it unplaced, or NULL when not kept or on error */
static struct tree_comment*
read_comment(serialization* ser) {
  struct location loc = {0, 0, 0};
  strview sv;

  if(!location(ser, &loc) || !string(ser, &sv) || !ser->comments)
    return NULL;

  return tree_comment_add(ser->comments, &loc, sv.str, sv.len);
}

/* the record at the cursor */
static union node*
read_node(serialization* ser) {
  uint64 head = 0, kind_u;
  enum kind kind;
  unsigned int flags;
  union node *n, **in_place = NULL; /* the list member stored after the fields */

  if(!ser->nodes) {
    ser->err = TREE_SER_ERR_BOUNDS;
    return NULL;
  }

  ser->nodes--;

  if(!(n = arena_alloc(ser->ar, sizeof(*n), __alignof__(union node)))) {
    ser->err = TREE_SER_ERR_OOM;
    return NULL;
  }

  if(!buffer_getuleb128(&ser->in, &head)) {
    ser->err = TREE_SER_ERR_VARINT;
    return NULL;
  }

  kind_u = head & ((1 << TREE_SER_KIND_BITS) - 1);

  if(kind_u > A_VBITOR) {
    ser->err = TREE_SER_ERR_KIND;
    return NULL;
  }

  flags = (unsigned int)(head >> TREE_SER_KIND_BITS);
  n->id = kind = (enum kind)kind_u;

  if(flags & FLAG_BGND)
    n->ncmd.bgnd = 1;

  switch(kind) {
    case N_SIMPLECMD: {
      union node **vars = &n->ncmd.vars, **args = &n->ncmd.args, **rdir = &n->ncmd.rdir, *c;
      uint64 count = 0;

      if(!buffer_getuleb128(&ser->in, &count)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      while(!ser->err && count--) {
        union node*** tail;

        if(!(c = read_node(ser)))
          break;

        if(c->id == N_ASSIGN) {
          c->id = N_ARG;
          tail = &vars;
        } else {
          tail = c->id == N_REDIR ? &rdir : &args;
        }

        **tail = c;
        *tail = &c->next;
      }
      break;
    }
    case N_PIPELINE: {
      size_t start = ser->in.p;
      uint64 ncmd = 0;

      /* the count of the list is ncmd: read it, leave it for read_list() */
      if(!buffer_getuleb128(&ser->in, &ncmd)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      ser->in.p = start;
      n->npipe.ncmd = ncmd;
      in_place = &n->npipe.cmds;
      break;
    }
    case N_NOT: n->nnot.pipeline = read_branch(ser); break;
    case N_TIME:
      n->ntime.posix = (flags & FLAG_POSIX) ? 1 : 0;
      n->ntime.pipeline = read_branch(ser);
      break;
    case N_AND:
    case N_OR:
      n->nandor.left = read_node(ser);
      n->nandor.right = read_node(ser);
      break;
    case N_SUBSHELL:
    case N_BRACEGROUP: {
      uint64 rdir = 0;

      if(!buffer_getuleb128(&ser->in, &rdir)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nlist.rdir = deserialize(ser, rdir);
      in_place = &n->nlist.cmds;
      break;
    }
    case N_FOR: {
      uint64 rdir = 0, args = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &args)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfor.has_in = (flags & FLAG_IN) ? 1 : 0;
      n->nfor.rdir = deserialize(ser, rdir);
      in_place = &n->nfor.cmds;
      n->nfor.args = deserialize(ser, args);

      if(flags & FLAG_VARN) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nfor.varn = (char*)sv.str;
      } else {
        /* a "for" always names its variable */
        ser->err = TREE_SER_ERR_KIND;
        return NULL;
      }

      if(flags & FLAG_LOC && !location(ser, &n->nfor.loc))
        return NULL;
      break;
    }
    case N_CASE: {
      uint64 rdir = 0;

      if(!buffer_getuleb128(&ser->in, &rdir)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncase.rdir = deserialize(ser, rdir);
      n->ncase.word = read_branch(ser);
      in_place = &n->ncase.list;
      break;
    }
    case N_CASENODE:
#if WITH_POSIX_2024
      n->ncasenode.fallthru = !!(flags & FLAG_FALLTHRU);
#else
      if(flags & FLAG_FALLTHRU) {
        ser->err = TREE_SER_ERR_KIND;
        return NULL;
      }
#endif

      n->ncasenode.pats = read_list(ser);
      in_place = &n->ncasenode.cmds;
      break;
    case N_IF: {
      uint64 rdir = 0, count = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &count)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      if(count < 2 || count > 3) {
        ser->err = TREE_SER_ERR_BOUNDS;
        return NULL;
      }

      n->nif.rdir = deserialize(ser, rdir);
      n->nif.test = read_branch(ser);
      n->nif.cmd0 = read_branch(ser);

      if(count == 3)
        n->nif.cmd1 = read_branch(ser);

      break;
    }
    case N_WHILE:
    case N_UNTIL: {
      uint64 rdir = 0;

      if(!buffer_getuleb128(&ser->in, &rdir)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nloop.rdir = deserialize(ser, rdir);
      n->nloop.test = read_branch(ser);
      in_place = &n->nloop.cmds;
      break;
    }
    case N_FUNCTION: {
      if(flags & FLAG_NAME) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nfunc.name = (char*)sv.str;
      } else {
        /* a function always has a name */
        ser->err = TREE_SER_ERR_KIND;
        return NULL;
      }

      in_place = &n->nfunc.body;

      if(flags & FLAG_LOC && !location(ser, &n->nfunc.loc))
        return NULL;
      break;
    }
    case N_LIST: {
      uint64 rdir = 0;

      if(!buffer_getuleb128(&ser->in, &rdir)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nlist.rdir = deserialize(ser, rdir);
      in_place = &n->nlist.cmds;
      break;
    }
    case N_ARG:
    case N_ASSIGN: {
      n->narg.flag = 0;
      in_place = &n->narg.list;
      break;
    }
    case N_REDIR: {
      uint64 flag = 0, data = 0, delim = 0;
      int64 fdes = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getsleb128(&ser->in, &fdes) ||
         !buffer_getuleb128(&ser->in, &data) || !buffer_getuleb128(&ser->in, &delim)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nredir.flag = flag;
      n->nredir.fdes = fdes;
      n->nredir.fd = NULL;
      n->nredir.data = deserialize(ser, data);
      n->nredir.delim = deserialize(ser, delim);

      if(flags & FLAG_WORD)
        n->nredir.word = read_branch(ser);
      break;
    }
    case N_ARGSTR: {
      uint64 flag = 0;
      strview sv;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      if(!string(ser, &sv))
        return NULL;

      n->nargstr.flag = flag;
      n->nargstr.view = sv;

      if(flags & FLAG_LOC && !location(ser, &n->nargstr.loc))
        return NULL;
      break;
    }
    case N_ARGPARAM: {
      uint64 flag = 0;
      int64 numb = 0;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.flag = flag;

      if(flags & FLAG_NAME) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nargparam.name = (char*)sv.str;
      }

      if(!buffer_getsleb128(&ser->in, &numb)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.numb = numb;

      if(flags & FLAG_LOC && !location(ser, &n->nargparam.loc))
        return NULL;

      if(flags & FLAG_WORD)
        n->nargparam.word = read_branch(ser);
      break;
    }
    case N_ARGCMD: {
      uint64 flag = 0;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargcmd.flag = flag;
      in_place = &n->nargcmd.list;
      break;
    }
    case N_ARGARITH: {
      uint64 flag = 0, tree = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getuleb128(&ser->in, &tree)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargarith.flag = flag;
      n->nargarith.tree = deserialize(ser, tree);
      break;
    }
    case A_NUM: {
      int64 num = 0;
      uint64 base = 0;

      if(!buffer_getsleb128(&ser->in, &num) || !buffer_getuleb128(&ser->in, &base)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narithnum.num = num;
      n->narithnum.base = base;
      break;
    }
    case A_TERNARY: {
      uint64 c = 0, t = 0, f = 0;

      if(!buffer_getuleb128(&ser->in, &c) || !buffer_getuleb128(&ser->in, &t) || !buffer_getuleb128(&ser->in, &f)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narithternary.cond = deserialize(ser, c);
      n->narithternary.ontrue = deserialize(ser, t);
      n->narithternary.onfalse = deserialize(ser, f);
      break;
    }
    case A_COMMA:
    case A_OR:
    case A_AND:
    case A_BITOR:
    case A_BITXOR:
    case A_BITAND:
    case A_EQ:
    case A_NE:
    case A_LT:
    case A_GT:
    case A_GE:
    case A_LE:
    case A_SHL:
    case A_SHR:
    case A_ADD:
    case A_SUB:
    case A_MUL:
    case A_DIV:
    case A_MOD:
    case A_EXP:
    case A_VASSIGN:
    case A_VADD:
    case A_VSUB:
    case A_VMUL:
    case A_VDIV:
    case A_VMOD:
    case A_VSHL:
    case A_VSHR:
    case A_VBITAND:
    case A_VBITXOR:
    case A_VBITOR:
      n->narithbinary.left = read_node(ser);
      n->narithbinary.right = read_node(ser);
      break;
    default:
      if(kind == A_PAREN || (kind >= A_UNARYMINUS && kind <= A_POSTINCR)) {
        uint64 sub = 0;

        if(!buffer_getuleb128(&ser->in, &sub)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->narithunary.node = deserialize(ser, sub);
      } else {
        ser->err = TREE_SER_ERR_KIND;
        return NULL;
      }
      break;
  }

  if(in_place && !ser->err)
    *in_place = read_list(ser);

  return ser->err ? NULL : n;
}

/* entry point: parses header + atom table, then materializes AST in arena a. */
union node*
tree_deserialize(arena* a, buffer* b, const char** file, struct tree_comments* comments, int* err) {
  serialization ser = {{0}, a, NULL, 0, 0, 0, 0, NULL, NULL, TREE_SER_OK};
  uint64 root_off = 0, atom_count = 0;
  union node* root = NULL;
  size_t blob_len = buffer_LEN(b);

  if(file)
    *file = NULL;

  ser.comments = comments;
  ser.in = *b;
  ser.in.x = buffer_PEEK(b);
  ser.in.p = 0;
  ser.in.n = blob_len;

  if(blob_len == 0) {
    if(err)
      *err = TREE_SER_OK;
    return NULL;
  }

  if(!tree_magic(ser.in.x, blob_len)) {
    ser.err = TREE_SER_ERR_MAGIC;
    goto done;
  }

  if(ser.in.x[TREE_SER_MAGIC_LEN - 1] == TREE_SER_STREAM_VERSION) {
    /* every chunk is a command: join them into one list */
    buffer rest;
    stralloc sa;
    union node *cmd, **tail = &root;
    int e = TREE_SER_OK;

    buffer_frombuf(&rest, ser.in.x + TREE_SER_MAGIC_LEN, blob_len - TREE_SER_MAGIC_LEN);
    stralloc_init(&sa);

    while((cmd = tree_chunk(a, &rest, &sa, comments, &e)))
      tail = tree_append(tail, cmd);

    ser.err = e;
    stralloc_free(&sa);
    goto done;
  }

  ser.inline_strings = ser.in.x[TREE_SER_MAGIC_LEN - 1] == TREE_SER_INLINE_VERSION;

  /* offsets in the blob count from the end of the magic */
  ser.in.x += TREE_SER_MAGIC_LEN;
  ser.in.n -= TREE_SER_MAGIC_LEN;
  blob_len -= TREE_SER_MAGIC_LEN;

  if(!buffer_getuleb128(&ser.in, &root_off) || (!ser.inline_strings && !buffer_getuleb128(&ser.in, &atom_count))) {
    ser.err = TREE_SER_ERR_VARINT;
    goto done;
  }

  if(atom_count > 0) {
    if(atom_count > blob_len || atom_count > (size_t)-1 / sizeof(strview)) {
      ser.err = TREE_SER_ERR_BOUNDS;
      goto done;
    }

    if(!(ser.atoms = alloc_zero(atom_count * sizeof(strview)))) {
      ser.err = TREE_SER_ERR_OOM;
      goto done;
    }

    ser.atom_count = (size_t)atom_count;

    for(size_t i = 0; i < ser.atom_count; i++) {
      uint64 alen = 0;

      if(!buffer_getuleb128(&ser.in, &alen)) {
        ser.err = TREE_SER_ERR_VARINT;
        goto done;
      }

      /* guard against overflow before checking remaining blob bytes */
      if(alen > buffer_LEN(&ser.in)) {
        ser.err = TREE_SER_ERR_BOUNDS;
        goto done;
      }

      if(!(ser.atoms[i].str = arena_strndup(a, buffer_PEEK(&ser.in), (size_t)alen))) {
        ser.err = TREE_SER_ERR_OOM;
        goto done;
      }

      ser.atoms[i].len = (size_t)alen;
      buffer_SKIP(&ser.in, (size_t)alen);
    }
  }

  ser.limit = ser.nodes = blob_len;
  root = deserialize(&ser, root_off);

done:
  alloc_free(ser.atoms);

  if(file)
    *file = !ser.err && ser.file && *ser.file ? ser.file : NULL;

  if(err)
    *err = ser.err;

  return ser.err ? NULL : root;
}