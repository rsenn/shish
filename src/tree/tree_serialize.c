#include "../tree_ser.h"
#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/fmt.h"
#include "../../lib/str.h"
#include <stdlib.h>

typedef struct {
  const char* str;
  size_t len, count;
} atom;

typedef struct {
  atom* atoms;
  size_t natoms, aatoms;
  stralloc out; /* node records, children before their parent */
  size_t base;  /* blob offset of out: root_off field + atom table */
  int strip_loc;
  enum tree_ser_err err;
} serialization;

/* signed values are stored the way fmt_sleb128() does it */
#define ZIGZAG(v) (((uint64)(v) << 1) ^ (uint64)((int64)(v) >> 63))

/* index of the string in the atom table, appended if new */
static uint64
intern(serialization* ser, const char* s, size_t len) {
  size_t i;

  if(!s)
    s = "";

  for(i = 0; i < ser->natoms; i++)
    if(ser->atoms[i].len == len && byte_equal(ser->atoms[i].str, len, s)) {
      ser->atoms[i].count++;
      return i;
    }

  if(ser->natoms == ser->aatoms) {
    size_t n = ser->aatoms ? ser->aatoms * 2 : 64;
    atom* v;

    if(!(v = alloc_re(ser->atoms, n * sizeof(*v)))) {
      ser->err = TREE_SER_ERR_OOM;
      return 0;
    }

    ser->atoms = v;
    ser->aatoms = n;
  }

  ser->atoms[i].str = s;
  ser->atoms[i].len = len;
  ser->atoms[i].count = 1;
  ser->natoms++;
  return i;
}

/* most used first, so they get the one-byte indices */
static int
atom_cmp(const void* a, const void* b) {
  const atom *x = a, *y = b;

  if(x->count != y->count)
    return x->count < y->count ? 1 : -1;

  if(x->len != y->len)
    return x->len < y->len ? -1 : 1;

  return byte_diff(x->str, x->len, y->str);
}

static int
put(stralloc* sa, uint64 v) {
  char tmp[FMT_ULEB128];

  return stralloc_catb(sa, tmp, fmt_uleb128(tmp, v));
}

/* appends n's children, then n itself; returns n's blob offset + 1, 0 for NULL */
static uint64
emit(serialization* ser, const union node* n) {
  uint64 f[9], next, ref;
  unsigned int flags = 0, i, k = 0;
  const struct location* loc = NULL;

  if(!n || ser->err)
    return 0;

  next = emit(ser, n->next);

  if(n->id < N_ARG && n->ncmd.bgnd)
    flags |= NODE_F_BGND;

#define CHILD(c) (f[k++] = emit(ser, (c)))
#define NUMBER(v) (f[k++] = (v))
#define STRING(s, len) (f[k++] = intern(ser, (s), (len)))

  switch(n->id) {
    case N_SIMPLECMD:
      CHILD(n->ncmd.rdir);
      CHILD(n->ncmd.vars);
      CHILD(n->ncmd.args);
      break;
    case N_PIPELINE:
      NUMBER(n->npipe.ncmd);
      CHILD(n->npipe.cmds);
      break;
    case N_NOT: CHILD(n->nnot.pipeline); break;
    case N_TIME:
      if(n->ntime.posix)
        flags |= NODE_F_POSIX;

      CHILD(n->ntime.pipeline);
      break;
    case N_AND:
    case N_OR:
      CHILD(n->nandor.left);
      CHILD(n->nandor.right);
      break;
    case N_SUBSHELL:
    case N_BRACEGROUP:
      CHILD(n->ngrp.rdir);
      CHILD(n->ngrp.cmds);
      break;
    case N_FOR:
      if(n->nfor.has_in)
        flags |= NODE_F_HAS_IN;

      CHILD(n->nfor.rdir);
      CHILD(n->nfor.cmds);
      CHILD(n->nfor.args);

      if(n->nfor.varn) {
        flags |= NODE_F_HAS_VARN;
        STRING(n->nfor.varn, str_len(n->nfor.varn));
      }

      loc = &n->nfor.loc;
      break;
    case N_CASE:
      CHILD(n->ncase.rdir);
      CHILD(n->ncase.list);
      CHILD(n->ncase.word);
      break;
    case N_CASENODE:
      CHILD(n->ncasenode.pats);
      CHILD(n->ncasenode.cmds);
      break;
    case N_IF:
      CHILD(n->nif.rdir);
      CHILD(n->nif.cmd0);
      CHILD(n->nif.cmd1);
      CHILD(n->nif.test);
      break;
    case N_WHILE:
    case N_UNTIL:
      CHILD(n->nloop.rdir);
      CHILD(n->nloop.cmds);
      CHILD(n->nloop.test);
      break;
    case N_FUNCTION:
      if(n->nfunc.name) {
        flags |= NODE_F_HAS_NAME;
        STRING(n->nfunc.name, str_len(n->nfunc.name));
      }

      CHILD(n->nfunc.body);
      loc = &n->nfunc.loc;
      break;
    case N_LIST:
      CHILD(n->nlist.rdir);
      CHILD(n->nlist.cmds);
      break;
    case N_ARG:
    case N_ASSIGN:
      NUMBER(n->narg.flag);
      CHILD(n->narg.list);
      break;
    case N_REDIR:
      NUMBER(n->nredir.flag);
      NUMBER(ZIGZAG(n->nredir.fdes));
      CHILD(n->nredir.word);
      /* data only chains the parser's pending here-docs, it owns nothing */
      NUMBER(0);
      CHILD(n->nredir.delim);
      break;
    case N_ARGSTR:
      NUMBER(n->nargstr.flag);
      STRING(n->nargstr.view.str, n->nargstr.view.len);
      loc = &n->nargstr.loc;
      break;
    case N_ARGPARAM:
      NUMBER(n->nargparam.flag);

      if(n->nargparam.name) {
        flags |= NODE_F_HAS_NAME;
        STRING(n->nargparam.name, str_len(n->nargparam.name));
      }

      CHILD(n->nargparam.word);
      NUMBER(ZIGZAG(n->nargparam.numb));
      loc = &n->nargparam.loc;
      break;
    case N_ARGCMD:
      NUMBER(n->nargcmd.flag);
      CHILD(n->nargcmd.list);
      break;
    case N_ARGARITH:
      NUMBER(n->nargarith.flag);
      CHILD(n->nargarith.tree);
      break;
    case A_NUM:
      NUMBER(ZIGZAG(n->narithnum.num));
      NUMBER(n->narithnum.base);
      break;
    case A_TERNARY:
      CHILD(n->narithternary.cond);
      CHILD(n->narithternary.ontrue);
      CHILD(n->narithternary.onfalse);
      break;
    default:
      if(n->id == A_PAREN || (n->id >= A_UNARYMINUS && n->id <= A_POSTINCR)) {
        CHILD(n->narithunary.node);
      } else if(n->id >= A_OR && n->id <= A_VBITOR) {
        CHILD(n->narithbinary.left);
        CHILD(n->narithbinary.right);
      } else {
        ser->err = TREE_SER_ERR_KIND;
        return 0;
      }
      break;
  }

#undef CHILD
#undef NUMBER
#undef STRING

  if(loc && !ser->strip_loc) {
    flags |= NODE_F_HAS_LOC;
    f[k++] = loc->line;
    f[k++] = loc->column;
    f[k++] = loc->offset;
  }

  ref = ser->base + ser->out.len + 1;

  if(!put(&ser->out, n->id) || !put(&ser->out, flags) || !put(&ser->out, next))
    ser->err = TREE_SER_ERR_OOM;

  for(i = 0; i < k; i++)
    if(!put(&ser->out, f[i]))
      ser->err = TREE_SER_ERR_OOM;

  return ref;
}

int
tree_serialize(buffer* b, const union node* root, unsigned int flags, int* err) {
  serialization ser = {0};
  stralloc atoms;
  uint64 root_off = 0;
  size_t i;

  ser.strip_loc = (flags & TREE_SER_STRIP_LOC) != 0;
  stralloc_init(&ser.out);
  stralloc_init(&atoms);

  /* first pass only collects the atoms */
  emit(&ser, root);

  if(ser.natoms > 1)
    qsort(ser.atoms, ser.natoms, sizeof(*ser.atoms), atom_cmp);

  if(!put(&atoms, ser.natoms))
    ser.err = TREE_SER_ERR_OOM;

  for(i = 0; i < ser.natoms; i++)
    if(!put(&atoms, ser.atoms[i].len) || !stralloc_catb(&atoms, ser.atoms[i].str, ser.atoms[i].len))
      ser.err = TREE_SER_ERR_OOM;

  /* offsets count from the blob start and so depend on the width of root_off:
     emit again until the assumed width holds */
  for(ser.base = atoms.len + 1; !ser.err;) {
    size_t base;

    ser.out.len = 0;
    root_off = emit(&ser, root);

    if((base = atoms.len + fmt_uleb128(NULL, root_off)) == ser.base)
      break;

    ser.base = base;
  }

  if(!ser.err && (buffer_put(b, TREE_SER_MAGIC, TREE_SER_MAGIC_LEN) || buffer_putuleb128(b, root_off) || buffer_putsa(b, &atoms) || buffer_putsa(b, &ser.out)))
    ser.err = TREE_SER_ERR_IO;

  alloc_free(ser.atoms);
  stralloc_free(&atoms);
  stralloc_free(&ser.out);

  if(err)
    *err = ser.err;

  return ser.err == TREE_SER_OK;
}
