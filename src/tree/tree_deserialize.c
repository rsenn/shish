#include "../tree.h"
#include "../tree_ser.h"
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
  enum tree_ser_err err;
} serialization;

static union node* read_node(serialization* ser);

/* the list at the cursor: count, records; linked through .next */
static union node*
read_list(serialization* ser) {
  union node *first = NULL, *prev = NULL, *n;
  uint64 count = 0;

  if(!buffer_getuleb128(&ser->in, &count))
    ser->err = TREE_SER_ERR_VARINT;

  while(!ser->err && count--) {
    if(!(n = read_node(ser)))
      break;

    if(!prev)
      first = n;
    else if(prev->id == N_FUNCTION)
      prev->nfunc.next = (struct nfunc*)n;
    else
      prev->next = n;

    prev = n;
  }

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

/* the record at the cursor */
static union node*
read_node(serialization* ser) {
  uint64 kind_u = 0, flags_u = 0;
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

  if(!buffer_getuleb128(&ser->in, &kind_u) || !buffer_getuleb128(&ser->in, &flags_u)) {
    ser->err = TREE_SER_ERR_VARINT;
    return NULL;
  }

  if(kind_u > A_VBITOR) {
    ser->err = TREE_SER_ERR_KIND;
    return NULL;
  }

  flags = (unsigned int)flags_u;
  n->id = kind = (enum kind)kind_u;

  if(flags & NODE_F_BGND)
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
      uint64 ncmd = 0;

      if(!buffer_getuleb128(&ser->in, &ncmd)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->npipe.ncmd = ncmd;
      in_place = &n->npipe.cmds;
      break;
    }
    case N_NOT: {
      uint64 p = 0;

      if(!buffer_getuleb128(&ser->in, &p)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nnot.pipeline = deserialize(ser, p);
      break;
    }
    case N_TIME: {
      uint64 p = 0;

      if(!buffer_getuleb128(&ser->in, &p)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ntime.posix = (flags & NODE_F_POSIX) ? 1 : 0;
      n->ntime.pipeline = deserialize(ser, p);
      break;
    }
    case N_AND:
    case N_OR: {
      uint64 l = 0, r = 0;

      if(!buffer_getuleb128(&ser->in, &l) || !buffer_getuleb128(&ser->in, &r)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nandor.left = deserialize(ser, l);
      n->nandor.right = deserialize(ser, r);
      break;
    }
    case N_SUBSHELL:
    case N_BRACEGROUP: {
      uint64 rdir = 0;

      if(!buffer_getuleb128(&ser->in, &rdir)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ngrp.rdir = deserialize(ser, rdir);
      in_place = &n->ngrp.cmds;
      break;
    }
    case N_FOR: {
      uint64 rdir = 0, args = 0, line = 0, col = 0, off_loc = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &args)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfor.has_in = (flags & NODE_F_HAS_IN) ? 1 : 0;
      n->nfor.rdir = deserialize(ser, rdir);
      in_place = &n->nfor.cmds;
      n->nfor.args = deserialize(ser, args);

      if(flags & NODE_F_HAS_VARN) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nfor.varn = (char*)sv.str;
      }

      if(flags & NODE_F_HAS_LOC) {
        if(!buffer_getuleb128(&ser->in, &line) || !buffer_getuleb128(&ser->in, &col) || !buffer_getuleb128(&ser->in, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nfor.loc = (struct location){line, col, off_loc};
      }
      break;
    }
    case N_CASE: {
      uint64 rdir = 0, word = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &word)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncase.rdir = deserialize(ser, rdir);
      n->ncase.word = deserialize(ser, word);
      in_place = &n->ncase.list;
      break;
    }
    case N_CASENODE: {
      uint64 pats = 0;

      if(!buffer_getuleb128(&ser->in, &pats)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncasenode.pats = deserialize(ser, pats);
      in_place = &n->ncasenode.cmds;
      break;
    }
    case N_IF: {
      uint64 rdir = 0, c0 = 0, c1 = 0, test = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &c0) || !buffer_getuleb128(&ser->in, &c1) ||
         !buffer_getuleb128(&ser->in, &test)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nif.rdir = deserialize(ser, rdir);
      n->nif.cmd0 = deserialize(ser, c0);
      n->nif.cmd1 = deserialize(ser, c1);
      n->nif.test = deserialize(ser, test);
      break;
    }
    case N_WHILE:
    case N_UNTIL: {
      uint64 rdir = 0, test = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &test)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nloop.rdir = deserialize(ser, rdir);
      in_place = &n->nloop.cmds;
      n->nloop.test = deserialize(ser, test);
      break;
    }
    case N_FUNCTION: {
      uint64 line = 0, col = 0, off_loc = 0;

      if(flags & NODE_F_HAS_NAME) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nfunc.name = (char*)sv.str;
      }

      in_place = &n->nfunc.body;

      if(flags & NODE_F_HAS_LOC) {
        if(!buffer_getuleb128(&ser->in, &line) || !buffer_getuleb128(&ser->in, &col) || !buffer_getuleb128(&ser->in, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nfunc.loc = (struct location){line, col, off_loc};
      }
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
      uint64 flag = 0;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narg.flag = flag;
      in_place = &n->narg.list;
      break;
    }
    case N_REDIR: {
      uint64 flag = 0, word = 0, data = 0, delim = 0;
      int64 fdes = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getsleb128(&ser->in, &fdes) || !buffer_getuleb128(&ser->in, &word) ||
         !buffer_getuleb128(&ser->in, &data) || !buffer_getuleb128(&ser->in, &delim)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nredir.flag = flag;
      n->nredir.fdes = fdes;
      n->nredir.fd = NULL;
      n->nredir.word = deserialize(ser, word);
      n->nredir.data = deserialize(ser, data);
      n->nredir.delim = deserialize(ser, delim);
      break;
    }
    case N_ARGSTR: {
      uint64 flag = 0, line = 0, col = 0, off_loc = 0;
      strview sv;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      if(!string(ser, &sv))
        return NULL;

      n->nargstr.flag = flag;
      n->nargstr.view = sv;

      if(flags & NODE_F_HAS_LOC) {
        if(!buffer_getuleb128(&ser->in, &line) || !buffer_getuleb128(&ser->in, &col) || !buffer_getuleb128(&ser->in, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }
        n->nargstr.loc = (struct location){line, col, off_loc};
      }
      break;
    }
    case N_ARGPARAM: {
      uint64 flag = 0, word = 0, line = 0, col = 0, off_loc = 0;
      int64 numb = 0;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.flag = flag;

      if(flags & NODE_F_HAS_NAME) {
        strview sv;

        if(!string(ser, &sv))
          return NULL;

        n->nargparam.name = (char*)sv.str;
      }

      if(!buffer_getuleb128(&ser->in, &word) || !buffer_getsleb128(&ser->in, &numb)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.word = deserialize(ser, word);
      n->nargparam.numb = numb;

      if(flags & NODE_F_HAS_LOC) {
        if(!buffer_getuleb128(&ser->in, &line) || !buffer_getuleb128(&ser->in, &col) || !buffer_getuleb128(&ser->in, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nargparam.loc = (struct location){line, col, off_loc};
      }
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
    default:
      if(kind == A_PAREN || (kind >= A_UNARYMINUS && kind <= A_POSTINCR)) {
        uint64 sub = 0;

        if(!buffer_getuleb128(&ser->in, &sub)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->narithunary.node = deserialize(ser, sub);
      } else if(kind >= A_OR && kind <= A_VBITOR) {
        uint64 l = 0, r = 0;

        if(!buffer_getuleb128(&ser->in, &l) || !buffer_getuleb128(&ser->in, &r)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->narithbinary.left = deserialize(ser, l);
        n->narithbinary.right = deserialize(ser, r);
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
tree_deserialize(arena* a, buffer* b, int* err) {
  serialization ser = {{0}, a, NULL, 0, 0, 0, 0, TREE_SER_OK};
  uint64 root_off = 0, atom_count = 0;
  union node* root = NULL;
  size_t blob_len = buffer_LEN(b);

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

  if(err)
    *err = ser.err;

  return ser.err ? NULL : root;
}