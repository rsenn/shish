#include "../tree.h"
#include "../tree_ser.h"
#include "../../lib/alloc.h"
#include "../../lib/arena.h"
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
  strview in;
  arena* ar;
  strview* atoms; /* borrowed views into ser.in; freed at end of tree_deserialize */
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

static union node*
deserialize(serialization* ser, uint64 biased_off) {
  size_t ei, pos, off;
  uint64 kind_u, flags_u, next_off;
  enum kind kind;
  unsigned int flags;
  entry* ex;
  union node *n, *next_node;

  /* 0 is the sentinel for a NULL node pointer. */
  if(biased_off == 0)
    return NULL;

  off = (size_t)(biased_off - 1);

  if(off >= strview_SIZE(&ser->in)) {
    ser->err = TREE_SER_ERR_BOUNDS;
    return NULL;
  }

  /* Reuse already-materialized DAG nodes; flag back-edges as cycles. */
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

  /* Register before recursing so self/mutual cycles are caught immediately. */
  ei = ser->entry_count++;
  pos = off;
  kind_u = flags_u = next_off = 0;

  ser->entries[ei].blob_off = off;
  ser->entries[ei].node = n;
  ser->entries[ei].state = 1;

  /* Common node header: kind, flags, and intrusive next pointer. */
  if(!strview_uleb128(&ser->in, &pos, &kind_u) || !strview_uleb128(&ser->in, &pos, &flags_u) || !strview_uleb128(&ser->in, &pos, &next_off)) {
    ser->err = TREE_SER_ERR_VARINT;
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

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &vars) || !strview_uleb128(&ser->in, &pos, &args)) {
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

      if(!strview_uleb128(&ser->in, &pos, &ncmd) || !strview_uleb128(&ser->in, &pos, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->npipe.ncmd = ncmd;
      n->npipe.cmds = deserialize(ser, cmds);
      break;
    }
    case N_NOT: {
      uint64 p = 0;

      if(!strview_uleb128(&ser->in, &pos, &p)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nnot.pipeline = deserialize(ser, p);
      break;
    }
    case N_TIME: {
      uint64 p = 0;

      if(!strview_uleb128(&ser->in, &pos, &p)) {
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

      if(!strview_uleb128(&ser->in, &pos, &l) || !strview_uleb128(&ser->in, &pos, &r)) {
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

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ngrp.rdir = deserialize(ser, rdir);
      n->ngrp.cmds = deserialize(ser, cmds);
      break;
    }
    case N_FOR: {
      uint64 rdir = 0, cmds = 0, args = 0, aid = 0, line = 0, col = 0, off_loc = 0;

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &cmds) || !strview_uleb128(&ser->in, &pos, &args)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfor.has_in = (flags & NODE_F_HAS_IN) ? 1 : 0;
      n->nfor.rdir = deserialize(ser, rdir);
      n->nfor.cmds = deserialize(ser, cmds);
      n->nfor.args = deserialize(ser, args);

      if(flags & NODE_F_HAS_VARN) {
        if(!strview_uleb128(&ser->in, &pos, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nfor.varn = arena_strndup(ser->ar, ser->atoms[aid].str, ser->atoms[aid].len);
        if(!n->nfor.varn) {
          ser->err = TREE_SER_ERR_OOM;
          return NULL;
        }
      }

      if(flags & NODE_F_HAS_LOC) {
        if(!strview_uleb128(&ser->in, &pos, &line) || !strview_uleb128(&ser->in, &pos, &col) || !strview_uleb128(&ser->in, &pos, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nfor.loc = (struct location){line, col, off_loc};
      }
      break;
    }
    case N_CASE: {
      uint64 rdir = 0, list = 0, word = 0;

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &list) || !strview_uleb128(&ser->in, &pos, &word)) {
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

      if(!strview_uleb128(&ser->in, &pos, &pats) || !strview_uleb128(&ser->in, &pos, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->ncasenode.pats = deserialize(ser, pats);
      n->ncasenode.cmds = deserialize(ser, cmds);
      break;
    }
    case N_IF: {
      uint64 rdir = 0, c0 = 0, c1 = 0, test = 0;

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &c0) || !strview_uleb128(&ser->in, &pos, &c1) ||
         !strview_uleb128(&ser->in, &pos, &test)) {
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

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &cmds) || !strview_uleb128(&ser->in, &pos, &test)) {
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
        if(!strview_uleb128(&ser->in, &pos, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nfunc.name = arena_strndup(ser->ar, ser->atoms[aid].str, ser->atoms[aid].len);
        if(!n->nfunc.name) {
          ser->err = TREE_SER_ERR_OOM;
          return NULL;
        }
      }

      if(!strview_uleb128(&ser->in, &pos, &body)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nfunc.body = deserialize(ser, body);

      if(flags & NODE_F_HAS_LOC) {
        if(!strview_uleb128(&ser->in, &pos, &line) || !strview_uleb128(&ser->in, &pos, &col) || !strview_uleb128(&ser->in, &pos, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nfunc.loc = (struct location){line, col, off_loc};
      }
      break;
    }
    case N_LIST: {
      uint64 rdir = 0, cmds = 0;

      if(!strview_uleb128(&ser->in, &pos, &rdir) || !strview_uleb128(&ser->in, &pos, &cmds)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nlist.rdir = deserialize(ser, rdir);
      n->nlist.cmds = deserialize(ser, cmds);
      break;
    }
    case N_ARG: {
      uint64 flag = 0, list = 0;

      if(!strview_uleb128(&ser->in, &pos, &flag) || !strview_uleb128(&ser->in, &pos, &list)) {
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

      if(!strview_uleb128(&ser->in, &pos, &flag) || !strview_sleb128(&ser->in, &pos, &fdes) || !strview_uleb128(&ser->in, &pos, &word) ||
         !strview_uleb128(&ser->in, &pos, &data) || !strview_uleb128(&ser->in, &pos, &delim)) {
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

      if(!strview_uleb128(&ser->in, &pos, &flag) || !strview_uleb128(&ser->in, &pos, &aid)) {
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
        if(!strview_uleb128(&ser->in, &pos, &line) || !strview_uleb128(&ser->in, &pos, &col) || !strview_uleb128(&ser->in, &pos, &off_loc)) {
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

      if(!strview_uleb128(&ser->in, &pos, &flag)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.flag = flag;

      if(flags & NODE_F_HAS_NAME) {
        if(!strview_uleb128(&ser->in, &pos, &aid) || aid >= ser->atom_count) {
          ser->err = TREE_SER_ERR_BOUNDS;
          return NULL;
        }

        n->nargparam.name = arena_strndup(ser->ar, ser->atoms[aid].str, ser->atoms[aid].len);
        if(!n->nargparam.name) {
          ser->err = TREE_SER_ERR_OOM;
          return NULL;
        }
      }

      if(!strview_uleb128(&ser->in, &pos, &word) || !strview_sleb128(&ser->in, &pos, &numb)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargparam.word = deserialize(ser, word);
      n->nargparam.numb = numb;

      if(flags & NODE_F_HAS_LOC) {
        if(!strview_uleb128(&ser->in, &pos, &line) || !strview_uleb128(&ser->in, &pos, &col) || !strview_uleb128(&ser->in, &pos, &off_loc)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->nargparam.loc = (struct location){line, col, off_loc};
      }
      break;
    }
    case N_ARGCMD: {
      uint64 flag = 0, list = 0;

      if(!strview_uleb128(&ser->in, &pos, &flag) || !strview_uleb128(&ser->in, &pos, &list)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->nargcmd.flag = flag;
      n->nargcmd.list = deserialize(ser, list);
      break;
    }
    case N_ARGARITH: {
      uint64 flag = 0, tree = 0;

      if(!strview_uleb128(&ser->in, &pos, &flag) || !strview_uleb128(&ser->in, &pos, &tree)) {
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

      if(!strview_sleb128(&ser->in, &pos, &num) || !strview_uleb128(&ser->in, &pos, &base)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narithnum.num = num;
      n->narithnum.base = base;
      break;
    }
    case A_TERNARY: {
      uint64 c = 0, t = 0, f = 0;

      if(!strview_uleb128(&ser->in, &pos, &c) || !strview_uleb128(&ser->in, &pos, &t) || !strview_uleb128(&ser->in, &pos, &f)) {
        ser->err = TREE_SER_ERR_VARINT;
        return NULL;
      }

      n->narithternary.cond = deserialize(ser, c);
      n->narithternary.ontrue = deserialize(ser, t);
      n->narithternary.onfalse = deserialize(ser, f);
      break;
    }
    default:
      if(kind >= A_UNARYMINUS && kind <= A_POSTINCR) {
        uint64 sub = 0;

        if(!strview_uleb128(&ser->in, &pos, &sub)) {
          ser->err = TREE_SER_ERR_VARINT;
          return NULL;
        }

        n->narithunary.node = deserialize(ser, sub);
      } else if(kind >= A_OR && kind <= A_VBITOR) {
        uint64 l = 0, r = 0;

        if(!strview_uleb128(&ser->in, &pos, &l) || !strview_uleb128(&ser->in, &pos, &r)) {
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

/* Entry point: parses header + atom table, then materializes AST in arena a. */
union node*
tree_deserialize(arena* a, strview v, int* err) {
  serialization ser = {v, a, NULL, 0, NULL, 0, 0, TREE_SER_OK};
  uint64 root_off = 0, atom_count = 0;
  union node* root = NULL;
  size_t pos = 0, blob_len = strview_SIZE(&ser.in);

  if(blob_len == 0) {
    if(err)
      *err = TREE_SER_OK;
    return NULL;
  }

  if(!strview_uleb128(&ser.in, &pos, &root_off) || !strview_uleb128(&ser.in, &pos, &atom_count)) {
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

      if(!strview_uleb128(&ser.in, &pos, &alen)) {
        ser.err = TREE_SER_ERR_VARINT;
        goto done;
      }

      /* Guard against overflow before checking remaining blob bytes. */
      if(alen > blob_len - pos) {
        ser.err = TREE_SER_ERR_BOUNDS;
        goto done;
      }

      ser.atoms[i].str = strview_BEGIN(&ser.in) + pos;
      ser.atoms[i].len = (size_t)alen;
      pos += (size_t)alen;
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