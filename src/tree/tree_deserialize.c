#include "../tree.h"
#include "../tree_ser.h"
#include "../../lib/alloc.h"
#include "../../lib/arena.h"
#include "../../lib/buffer.h"
#include "../../lib/byte.h"
#include "../../lib/uint64.h"
#include "../../lib/scan.h"
#include "../../lib/strview.h"

/* Memoization entry for offset-addressed AST nodes (supports DAG sharing and
 * rejects cyclic graphs during recursive deserialization). */
typedef struct {
  size_t blob_off; /* un-biased offset (biased_off - 1) */
  node_t* node;
  unsigned state : 2; /* 1 = visiting (on call stack), 2 = done */
} entry;

typedef struct {
  buffer in;
  arena* ar;
  strview* atoms; /* NUL-terminated copies in ar */
  size_t atom_count;
  entry* entries;
  size_t entry_count, entry_cap;
  enum tree_ser_err err;
} serialization;

/* Linear scan over seen offsets; fine for typical ASTs, swap for a hash table
 * if serialized graphs grow very large. */
static entry*
lookup(serialization* ser, size_t off) {
  for(size_t i = 0; i < ser->entry_count; i++)
    if(ser->entries[i].blob_off == off)
      return &ser->entries[i];

  return NULL;
}

static union node* read_node(serialization* ser, uint64 biased_off);

/* the nodes are addressed by offset, so every call seeks and restores the cursor. */
static union node*
deserialize(serialization* ser, uint64 biased_off) {
  size_t save = ser->in.p;
  union node* n = read_node(ser, biased_off);

  ser->in.p = save;
  return n;
}

static union node*
read_node(serialization* ser, uint64 biased_off) {
  size_t ei, off;
  uint64 kind_u, flags_u, next_off;
  enum kind kind;
  unsigned int flags;
  entry* ex;
  union node *n, *next_node;

  /* 0 is the sentinel for a NULL node pointer. */
  if(biased_off == 0 || ser->err)
    return NULL;

  off = (size_t)(biased_off - 1);

  if(off >= ser->in.n) {
    ser->err = TREE_SER_ERR_BOUNDS;
    return NULL;
  }

  /* reuse already-materialized DAG nodes; flag back-edges as cycles. */
  if((ex = lookup(ser, off))) {
    if(ex->state == 1) {
      ser->err = TREE_SER_ERR_CYCLE;
      return NULL;
    }

    return ex->node;
  }

  if(ser->entry_count == ser->entry_cap) {
    size_t ncap = ser->entry_cap ? ser->entry_cap * 2 : 64;
    entry* ne;

    if(ncap < ser->entry_cap || ncap > (size_t)-1 / sizeof(*ne)) {
      ser->err = TREE_SER_ERR_OOM;
      return NULL;
    }

    if(!(ne = alloc_re(ser->entries, ncap * sizeof(*ne)))) {
      ser->err = TREE_SER_ERR_OOM;
      return NULL;
    }

    ser->entries = ne;
    ser->entry_cap = ncap;
  }

  if(!(n = arena_alloc(ser->ar, sizeof(*n), __alignof__(union node)))) {
    ser->err = TREE_SER_ERR_OOM;
    return NULL;
  }

  /* register before recursing so self/mutual cycles are caught immediately. */
  ei = ser->entry_count++;
  ser->in.p = off;
  kind_u = flags_u = next_off = 0;

  ser->entries[ei].blob_off = off;
  ser->entries[ei].node = n;
  ser->entries[ei].state = 1;

  /* common node header: kind, flags, and intrusive next pointer. */
  if(!buffer_getuleb128(&ser->in, &kind_u) || !buffer_getuleb128(&ser->in, &flags_u) || !buffer_getuleb128(&ser->in, &next_off)) {
    ser->err = TREE_SER_ERR_VARINT;
    return NULL;
  }

  if(kind_u > A_VBITOR) {
    ser->err = TREE_SER_ERR_KIND;
    return NULL;
  }

  flags = (unsigned int)flags_u;
  n->id = kind = (enum kind)kind_u;
  next_node = deserialize(ser, next_off);

  if(ser->err)
    return NULL;

  if(kind == N_FUNCTION)
    n->nfunc.next = (struct nfunc*)next_node;
  else
    n->next = next_node;

  if(flags & NODE_F_BGND)
    n->ncmd.bgnd = 1;

  switch(kind) {
    case N_SIMPLECMD: {
      uint64 rdir = 0, vars = 0, args = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &vars) || !buffer_getuleb128(&ser->in, &args)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncmd.rdir = deserialize(ser, rdir);
      n->ncmd.vars = deserialize(ser, vars);
      n->ncmd.args = deserialize(ser, args);
      break;
    }
    case N_PIPELINE: {
      uint64 ncmd = 0, cmds = 0;

      if(!buffer_getuleb128(&ser->in, &ncmd) || !buffer_getuleb128(&ser->in, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->npipe.ncmd = ncmd;
      n->npipe.cmds = deserialize(ser, cmds);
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
      uint64 rdir = 0, cmds = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ngrp.rdir = deserialize(ser, rdir);
      n->ngrp.cmds = deserialize(ser, cmds);
      break;
    }
    case N_FOR: {
      uint64 rdir = 0, cmds = 0, args = 0, aid = 0, line = 0, col = 0, off_loc = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &cmds) || !buffer_getuleb128(&ser->in, &args)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfor.has_in = (flags & NODE_F_HAS_IN) ? 1 : 0;
      n->nfor.rdir = deserialize(ser, rdir);
      n->nfor.cmds = deserialize(ser, cmds);
      n->nfor.args = deserialize(ser, args);

      if(flags & NODE_F_HAS_VARN) {
        if(!buffer_getuleb128(&ser->in, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nfor.varn = (char*)ser->atoms[aid].str;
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
      uint64 rdir = 0, list = 0, word = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &list) || !buffer_getuleb128(&ser->in, &word)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncase.rdir = deserialize(ser, rdir);
      n->ncase.list = deserialize(ser, list);
      n->ncase.word = deserialize(ser, word);
      break;
    }
    case N_CASENODE: {
      uint64 pats = 0, cmds = 0;

      if(!buffer_getuleb128(&ser->in, &pats) || !buffer_getuleb128(&ser->in, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncasenode.pats = deserialize(ser, pats);
      n->ncasenode.cmds = deserialize(ser, cmds);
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
      uint64 rdir = 0, cmds = 0, test = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &cmds) || !buffer_getuleb128(&ser->in, &test)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nloop.rdir = deserialize(ser, rdir);
      n->nloop.cmds = deserialize(ser, cmds);
      n->nloop.test = deserialize(ser, test);
      break;
    }
    case N_FUNCTION: {
      uint64 aid = 0, body = 0, line = 0, col = 0, off_loc = 0;

      if(flags & NODE_F_HAS_NAME) {
        if(!buffer_getuleb128(&ser->in, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nfunc.name = (char*)ser->atoms[aid].str;
      }

      if(!buffer_getuleb128(&ser->in, &body)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfunc.body = deserialize(ser, body);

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
      uint64 rdir = 0, cmds = 0;

      if(!buffer_getuleb128(&ser->in, &rdir) || !buffer_getuleb128(&ser->in, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nlist.rdir = deserialize(ser, rdir);
      n->nlist.cmds = deserialize(ser, cmds);
      break;
    }
    case N_ARG:
    case N_ASSIGN: {
      uint64 flag = 0, list = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getuleb128(&ser->in, &list)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narg.flag = flag;
      n->narg.list = deserialize(ser, list);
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
      uint64 flag = 0, aid = 0, line = 0, col = 0, off_loc = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getuleb128(&ser->in, &aid)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      if(aid >= ser->atom_count) {
        ser->err = TREE_SER_ERR_BOUNDS;
        return NULL;
      }

      n->nargstr.flag = flag;
      n->nargstr.view = ser->atoms[aid];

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
      uint64 flag = 0, aid = 0, word = 0, line = 0, col = 0, off_loc = 0;
      int64 numb = 0;

      if(!buffer_getuleb128(&ser->in, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.flag = flag;

      if(flags & NODE_F_HAS_NAME) {
        if(!buffer_getuleb128(&ser->in, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nargparam.name = (char*)ser->atoms[aid].str;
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
      uint64 flag = 0, list = 0;

      if(!buffer_getuleb128(&ser->in, &flag) || !buffer_getuleb128(&ser->in, &list)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargcmd.flag = flag;
      n->nargcmd.list = deserialize(ser, list);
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

  if(ser->err)
    return NULL;

  ser->entries[ei].state = 2;
  return n;
}

/* entry point: parses header + atom table, then materializes AST in arena a. */
union node*
tree_deserialize(arena* a, buffer* b, int* err) {
  serialization ser = {{0}, a, NULL, 0, NULL, 0, 0, TREE_SER_OK};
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

  if(blob_len < TREE_SER_MAGIC_LEN || byte_diff(ser.in.x, TREE_SER_MAGIC_LEN, TREE_SER_MAGIC)) {
    ser.err = TREE_SER_ERR_MAGIC;
    goto done;
  }

  /* offsets in the blob count from the end of the magic */
  ser.in.x += TREE_SER_MAGIC_LEN;
  ser.in.n -= TREE_SER_MAGIC_LEN;
  blob_len -= TREE_SER_MAGIC_LEN;

  if(!buffer_getuleb128(&ser.in, &root_off) || !buffer_getuleb128(&ser.in, &atom_count)) {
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

  root = deserialize(&ser, root_off);

done:
  alloc_free(ser.entries);
  alloc_free(ser.atoms);

  if(err)
    *err = ser.err;

  return ser.err ? NULL : root;
}