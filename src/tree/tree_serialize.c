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
  stralloc out; /* lists, children before their parent */
  stralloc rec; /* stack of the records of the unfinished lists */
  size_t base;  /* blob offset of out: root_off field + atom table */
  unsigned strip_loc : 1, inline_strings : 1;
  const char* file; /* the script name of the locations */
  const struct tree_comments* comments;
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

static uint64 emit(serialization* ser, const union node* n);

/* the first number of a record */
static int
header(serialization* ser, int kind, unsigned int flags) {
  return put(&ser->rec, (uint64)flags << TREE_SER_KIND_BITS | kind);
}

static void record(serialization* ser, const union node* n, int id);

static size_t
length(const union node* n) {
  size_t count = 0;

  for(; n; n = n->next)
    count++;

  return count;
}

/* a string field: an atom index, or length and bytes */
static void
string(serialization* ser, const char* s, size_t len) {
  if(!put(&ser->rec, ser->inline_strings ? len : intern(ser, s, len)) || (ser->inline_strings && !stralloc_catb(&ser->rec, s, len)))
    ser->err = TREE_SER_ERR_OOM;
}

/* how many comments belong to the list starting at list */
static size_t
comment_count(serialization* ser, const union node* list) {
  size_t i, count = 0;

  for(i = 0; ser->comments && i < ser->comments->n; i++)
    count += ser->comments->v[i].placed && ser->comments->v[i].list == list;

  return count;
}

/* the comment records before item index of list */
static void
comments(serialization* ser, const union node* list, size_t index) {
  size_t i;

  for(i = 0; ser->comments && i < ser->comments->n; i++) {
    const struct tree_comment* c = &ser->comments->v[i];
    size_t len = ser->strip_loc ? 0 : str_len(ser->file);

    if(!c->placed || c->list != list || c->index != index)
      continue;

    if(!put(&ser->rec, TREE_SER_COMMENT))
      ser->err = TREE_SER_ERR_OOM;

    string(ser, ser->file, len);

    if(!put(&ser->rec, ser->strip_loc ? 0 : c->loc.line) || !put(&ser->rec, ser->strip_loc ? 0 : c->loc.column) ||
       !put(&ser->rec, ser->strip_loc ? 0 : c->loc.offset))
      ser->err = TREE_SER_ERR_OOM;

    string(ser, c->str, c->len);
  }
}

/* records in place; id overrides their kind, unless negative */
static void
records(serialization* ser, const union node* n, int id) {
  for(; n && !ser->err; n = n->next)
    record(ser, n, id < 0 ? n->id : id);
}

/* a list in place: count, records */
static void
in_place(serialization* ser, const union node* n) {
  const union node* list = n;
  size_t i = 0;

  if(!put(&ser->rec, length(n) + comment_count(ser, list)))
    ser->err = TREE_SER_ERR_OOM;

  for(; n && !ser->err; n = n->next, i++) {
    comments(ser, list, i);
    record(ser, n, n->id);
  }

  comments(ser, list, i);
}

/* a branch is one record; no or several nodes go into a list node */
static void
branch(serialization* ser, const union node* n) {
  if(n && !n->next && !comment_count(ser, n)) {
    record(ser, n, n->id);
    return;
  }

  /* kind, flags, rdir */
  if(!header(ser, N_LIST, FLAG_WRAP) || !put(&ser->rec, 0))
    ser->err = TREE_SER_ERR_OOM;

  in_place(ser, n);
}

/* a chain of word parts is written as a word node */
static void
word(serialization* ser, const union node* n) {
  if(n->id == N_ARG && !n->next) {
    record(ser, n, n->id);
    return;
  }

  /* kind, flags */
  if(!header(ser, N_ARG, FLAG_WRAP))
    ser->err = TREE_SER_ERR_OOM;

  in_place(ser, n);
}

/* file, line, column, offset */
static void
location(serialization* ser, const struct location* loc) {
  size_t len = str_len(ser->file);

  if(!put(&ser->rec, ser->inline_strings ? len : intern(ser, ser->file, len)) || (ser->inline_strings && !stralloc_catb(&ser->rec, ser->file, len)) ||
     !put(&ser->rec, loc->line) || !put(&ser->rec, loc->column) || !put(&ser->rec, loc->offset))
    ser->err = TREE_SER_ERR_OOM;
}

/* appends n's children to out, then n's record (as kind id) to rec */
static void
record(serialization* ser, const union node* n, int id) {
  uint64 f[9];
  const char* str = NULL; /* an inline string follows its length, f[at] */
  size_t slen = 0;
  unsigned int at = 0;
  unsigned int flags = 0, i, k = 0;
  const struct location* loc = NULL;

  if(n->id < N_ARG && n->ncmd.bgnd)
    flags |= FLAG_BGND;

#define CHILD(c) (f[k++] = emit(ser, (c)))
#define NUMBER(v) (f[k++] = (v))
#define STRING(s, len) (ser->inline_strings ? (str = (s), slen = (len), at = k, f[k++] = slen) : (f[k++] = intern(ser, (s), (len))))

  switch(n->id) {
    case N_SIMPLECMD: break;
    case N_PIPELINE: break; /* the count of its list is ncmd */
    case N_NOT: break;
    case N_TIME:
      if(n->ntime.posix)
        flags |= FLAG_POSIX;

      break;
    case N_AND:
    case N_OR: break;
    case N_SUBSHELL:
    case N_BRACEGROUP: CHILD(n->nlist.rdir); break;
    case N_FOR:
      if(n->nfor.has_in)
        flags |= FLAG_IN;

      CHILD(n->nfor.rdir);
      CHILD(n->nfor.args);

      if(n->nfor.varn) {
        flags |= FLAG_VARN;
        STRING(n->nfor.varn, str_len(n->nfor.varn));
      }

      loc = &n->nfor.loc;
      break;
    case N_CASE:
      CHILD(n->ncase.rdir);
      break;
    case N_CASENODE:
      if(n->ncasenode.fallthru)
        flags |= FLAG_FALLTHRU;

      break;
    case N_IF: CHILD(n->nif.rdir); break;
    case N_WHILE:
    case N_UNTIL: CHILD(n->nloop.rdir); break;
    case N_FUNCTION:
      if(n->nfunc.name) {
        flags |= FLAG_NAME;
        STRING(n->nfunc.name, str_len(n->nfunc.name));
      }

      loc = &n->nfunc.loc;
      break;
    case N_LIST: CHILD(n->nlist.rdir); break;
    case N_ARG:
    case N_ASSIGN: break; /* narg.flag: nothing sets it */
    case N_REDIR:
      NUMBER(n->nredir.flag);
      NUMBER(ZIGZAG(n->nredir.fdes));

      if(n->nredir.word)
        flags |= FLAG_WORD;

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
        flags |= FLAG_NAME;
        STRING(n->nargparam.name, str_len(n->nargparam.name));
      }

      if(n->nargparam.word)
        flags |= FLAG_WORD;

      NUMBER(ZIGZAG(n->nargparam.numb));
      loc = &n->nargparam.loc;
      break;
    case N_ARGCMD: NUMBER(n->nargcmd.flag); break;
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
      CHILD(n->narithbinary.left);
      CHILD(n->narithbinary.right);
      break;
    default:
      if(n->id == A_PAREN || (n->id >= A_UNARYMINUS && n->id <= A_POSTINCR)) {
        CHILD(n->narithunary.node);
      } else {
        ser->err = TREE_SER_ERR_KIND;
        return;
      }
      break;
  }

#undef CHILD
#undef NUMBER
#undef STRING

  if(loc && !ser->strip_loc)
    flags |= FLAG_LOC;

  if(!header(ser, id, flags))
    ser->err = TREE_SER_ERR_OOM;

  for(i = 0; i < k; i++)
    if(!put(&ser->rec, f[i]) || (str && i == at && !stralloc_catb(&ser->rec, str, slen)))
      ser->err = TREE_SER_ERR_OOM;

  if(flags & FLAG_LOC)
    location(ser, loc);

  /* lists that follow their record in place */
  switch(n->id) {
    case N_ARG:
    case N_ASSIGN: in_place(ser, n->narg.list); break;
    case N_ARGPARAM:
      if(n->nargparam.word)
        branch(ser, n->nargparam.word);

      break;
    case N_REDIR:
      if(n->nredir.word)
        word(ser, n->nredir.word);

      break;
    case N_CASE:
      branch(ser, n->ncase.word);
      in_place(ser, n->ncase.list);
      break;
    case N_ARGCMD: in_place(ser, n->nargcmd.list); break;
    case N_PIPELINE: in_place(ser, n->npipe.cmds); break;
    case N_SUBSHELL:
    case N_BRACEGROUP: in_place(ser, n->nlist.cmds); break;
    case N_FOR: in_place(ser, n->nfor.cmds); break;
    case N_CASENODE:
      in_place(ser, n->ncasenode.pats);
      in_place(ser, n->ncasenode.cmds);
      break;
    case N_WHILE:
    case N_UNTIL:
      branch(ser, n->nloop.test);
      in_place(ser, n->nloop.cmds);
      break;
    case N_NOT: branch(ser, n->nnot.pipeline); break;
    case N_TIME: branch(ser, n->ntime.pipeline); break;
    case N_IF:
      if(!put(&ser->rec, n->nif.cmd1 ? 3 : 2))
        ser->err = TREE_SER_ERR_OOM;

      branch(ser, n->nif.test);
      branch(ser, n->nif.cmd0);

      if(n->nif.cmd1)
        branch(ser, n->nif.cmd1);

      break;
    case N_FUNCTION: in_place(ser, n->nfunc.body); break;
    case N_LIST: in_place(ser, n->nlist.cmds); break;
    case N_SIMPLECMD:
      if(!put(&ser->rec, length(n->ncmd.vars) + length(n->ncmd.args) + length(n->ncmd.rdir)))
        ser->err = TREE_SER_ERR_OOM;

      records(ser, n->ncmd.vars, N_ASSIGN);
      records(ser, n->ncmd.args, -1);
      records(ser, n->ncmd.rdir, -1);
      break;
    case N_AND:
    case N_OR:
      branch(ser, n->nandor.left);
      branch(ser, n->nandor.right);
      break;
    default:
      /* the unary operators lie between the two binary ranges */
      if(n->id >= A_COMMA && n->id <= A_VBITOR && !(n->id >= A_UNARYMINUS && n->id <= A_POSTINCR)) {
        branch(ser, n->narithbinary.left);
        branch(ser, n->narithbinary.right);
      }
      break;
  }
}

/* appends the list starting at n; returns its blob offset + 1, 0 for NULL. The
 * root of a script of comments only is a list of them.
 *
 *   root  0: a list inside the tree   1: the root list   2: n alone, a chunk
 * ----------------------------------------------------------------------- */
static uint64
emit_list(serialization* ser, const union node* n, int root) {
  const union node* list = n;
  size_t mark = ser->rec.len, count = 0, extra = n || root ? comment_count(ser, n) : 0, i = 0;
  uint64 ref;

  if(!n && !extra)
    return 0;

  for(; n && !ser->err; n = root == 2 ? NULL : n->next, i++) {
    comments(ser, list, i);
    record(ser, n, n->id);
  }

  if(extra)
    comments(ser, list, i);

  count = i + extra;

  if(ser->err)
    return 0;

  ref = ser->base + ser->out.len + 1;

  if(!put(&ser->out, count) || !stralloc_catb(&ser->out, ser->rec.s + mark, ser->rec.len - mark))
    ser->err = TREE_SER_ERR_OOM;

  ser->rec.len = mark;
  return ref;
}

static uint64
emit(serialization* ser, const union node* n) {
  return emit_list(ser, n, 0);
}

/* emits n (the list, or with root == 2 the node alone) until the offsets agree with
 * the width of root_off, which comes first in the blob and ahead of them; pre is the
 * size of what comes before it. Returns the offset of n's list. */
static uint64
settle(serialization* ser, size_t pre, const union node* n, int root) {
  uint64 off = 0;
  size_t base;

  for(ser->base = pre + 1; !ser->err;) {
    ser->out.len = ser->rec.len = 0;
    off = emit_list(ser, n, root);

    if((base = pre + fmt_uleb128(NULL, off)) == ser->base)
      break;

    ser->base = base;
  }

  return off;
}

int
tree_serialize(buffer* b, const union node* root, unsigned int flags, const char* file, const struct tree_comments* list, int* err) {
  serialization ser = {0};
  stralloc atoms;
  char magic[] = TREE_SER_MAGIC;
  uint64 root_off = 0;
  size_t i;

  ser.file = file ? file : "";
  ser.comments = flags & TREE_SER_STREAM ? NULL : list;
  ser.strip_loc = (flags & TREE_SER_STRIP_LOC) != 0;
  ser.inline_strings = (flags & (TREE_SER_INLINE | TREE_SER_STREAM)) != 0;
  stralloc_init(&ser.out);
  stralloc_init(&ser.rec);
  stralloc_init(&atoms);

  if(flags & TREE_SER_STREAM) {
    const union node* n;

    magic[TREE_SER_MAGIC_LEN - 1] = TREE_SER_STREAM_VERSION;

    if(buffer_put(b, magic, TREE_SER_MAGIC_LEN))
      ser.err = TREE_SER_ERR_IO;

    /* one inline blob per command, each behind its length */
    for(n = root; n && !ser.err; n = n->next) {
      uint64 off = settle(&ser, 0, n, 2);

      magic[TREE_SER_MAGIC_LEN - 1] = TREE_SER_INLINE_VERSION;

      if(!ser.err && (buffer_putuleb128(b, TREE_SER_MAGIC_LEN + fmt_uleb128(NULL, off) + ser.out.len) || buffer_put(b, magic, TREE_SER_MAGIC_LEN) ||
                      buffer_putuleb128(b, off) || buffer_putsa(b, &ser.out)))
        ser.err = TREE_SER_ERR_IO;
    }

    if(!ser.err && buffer_putuleb128(b, 0))
      ser.err = TREE_SER_ERR_IO;

    goto done;
  }

  if(!ser.inline_strings) {
    /* first pass only collects the atoms */
    emit_list(&ser, root, 1);

    if(ser.natoms > 1)
      qsort(ser.atoms, ser.natoms, sizeof(*ser.atoms), atom_cmp);

    if(!put(&atoms, ser.natoms))
      ser.err = TREE_SER_ERR_OOM;

    for(i = 0; i < ser.natoms; i++)
      if(!put(&atoms, ser.atoms[i].len) || !stralloc_catb(&atoms, ser.atoms[i].str, ser.atoms[i].len))
        ser.err = TREE_SER_ERR_OOM;
  }

  /* offsets count from the blob start and so depend on the width of root_off */
  root_off = settle(&ser, atoms.len, root, 1);

  magic[TREE_SER_MAGIC_LEN - 1] = ser.inline_strings ? TREE_SER_INLINE_VERSION : TREE_SER_MAGIC[TREE_SER_MAGIC_LEN - 1];

  if(!ser.err && (buffer_put(b, magic, TREE_SER_MAGIC_LEN) || buffer_putuleb128(b, root_off) || buffer_putsa(b, &atoms) || buffer_putsa(b, &ser.out)))
    ser.err = TREE_SER_ERR_IO;

done:
  alloc_free(ser.atoms);
  stralloc_free(&atoms);
  stralloc_free(&ser.out);
  stralloc_free(&ser.rec);

  if(err)
    *err = ser.err;

  return ser.err == TREE_SER_OK;
}
