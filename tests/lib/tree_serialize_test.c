#include "../../src/tree_ser.h"
#include "../../src/fd.h"
#include "../../src/fdtable.h"
#include "../../src/parse.h"
#include "../../src/sh.h"
#include "../../src/source.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"

/* defined by each program's main file */
const char* sh_name = "tree_serialize_test";
int sh_interactive = 0;

static int failed;

static void
check(int ok, const char* what) {
  buffer_puts(buffer_1, what);
  buffer_puts(buffer_1, ok ? ": OK\n" : ": FAIL\n");
  buffer_flush(buffer_1);
  failed += !ok;
}

/* the parser reads through the fd table, set up as each program's main does */
static void
init(void) {
  int e, v;

  fd_expected = STDERR_FILENO + 1;

  for(e = STDIN_FILENO; e <= STDERR_FILENO; e++) {
    int flags;

    if((flags = fdtable_check(e))) {
      struct fd* fd = fd_mallocb();

      fd_push(fd, e, flags | FD_FREE);
      fd_setfd(fd, e);
    } else if(e < fd_expected)
      fd_expected = e;
  }

  fdtable_foreach(v) {
    fd_stat(fdtable[v]);
    fd_setbuf(fdtable[v], &fdtable[v][1], FD_BUFSIZE);
  }
}

static union node*
parse(const char* src) {
  static struct fd fd;
  static struct source srcbuf;
  struct parser p;
  union node *script = 0, **nptr = &script;

  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&srcbuf);
  fd_string(&fd, src, str_len(src));
  parse_init(&p, P_DEFAULT);

  for(;;) {
    p.pushback = 0;

    if(parse_gettok(&p, P_DEFAULT) & T_EOF)
      break;

    p.pushback++;
    nptr = tree_append(nptr, parse_list(&p));
  }

  source_popfd(&fd);
  return script;
}

static int
pack(stralloc* sa, const union node* tree, unsigned int flags) {
  buffer b = BUFFER_INIT_SA(sa);
  int err;

  sa->len = 0;
  return tree_serialize(&b, tree, flags, "t.sh", NULL, &err) && err == TREE_SER_OK;
}

static union node*
load(arena* a, const char* x, size_t len, int* err) {
  buffer b;

  buffer_frombuf(&b, x, len);
  return tree_deserialize(a, &b, NULL, NULL, err);
}

static const char* script = "v=1 w=\"a $v ${v:-b} ${#v} ${v##*/}\" cmd -x 'q u' $(date) `id` >out 2>&1 <in &\n"
                            "a | b | c && d || ! e; time -p f\n"
                            "( g ); { h; } 2>/dev/null\n"
                            "for i in 1 2; do j; done; for k; do :; done\n"
                            "case $x in a|b) l ;; *) ;; esac\n"
                            "if m; then n; elif o; then p; else q; fi\n"
                            "while r; do s; done; until t; do u; done\n"
                            "fn() { echo \"$1\" $((-a + (b * 3) - ++c)) $((d ? e : f)) $((g += 017 << 0x2)) $((!h == ~i++)); }\n"
                            "cat <<EOF\nhere $y\nEOF\n"
                            "echo ~/x {1,2} *.c \"\"\n";

int
main(void) {
  unsigned int flags;
  union node* tree;
  stralloc blob, again, want, got;
  arena a;
  size_t i;
  int err, ok = 1;

  init();
  tree = parse(script);
  stralloc_init(&blob);
  stralloc_init(&again);
  stralloc_init(&want);
  stralloc_init(&got);
  arena_init(&a, &arena_heap, 0);
  tree_catlist(tree, &want, "\n");

  for(flags = 0; flags <= TREE_SER_STRIP_LOC; flags++) {
    union node* copy;

    check(pack(&blob, tree, flags), "tree serializes");
    check((copy = load(&a, blob.s, blob.len, &err)) && err == TREE_SER_OK, "blob deserializes");

    if(!copy)
      continue;

    check(pack(&again, copy, flags) && again.len == blob.len && !byte_diff(again.s, blob.len, blob.s), "a second serialization is byte-identical");

    byte_zero(blob.s, blob.len);
    got.len = 0;
    tree_catlist(copy, &got, "\n");
    check(got.len == want.len && !byte_diff(got.s, got.len, want.s), "the copy prints like the original, without the blob");
    arena_reset(&a);
  }

  check(pack(&blob, 0, 0) && !load(&a, blob.s, blob.len, &err) && err == TREE_SER_OK, "an empty tree stays empty");

  pack(&blob, tree, 0);

  for(i = 1; i < blob.len; i++) {
    if(load(&a, blob.s, i, &err) || err == TREE_SER_OK)
      ok = 0;

    arena_reset(&a);
  }

  check(ok, "every truncated blob is rejected");

  /* damaged blobs may decode or not, they must only not crash */
  for(i = 0; i < blob.len; i++) {
    static const unsigned char bits[] = {0x01, 0x7f, 0x80, 0xff};
    size_t j;

    for(j = 0; j < sizeof(bits); j++) {
      blob.s[i] ^= bits[j];
      load(&a, blob.s, blob.len, &err);
      blob.s[i] ^= bits[j];
      arena_reset(&a);
    }
  }

  check(1, "damaged blobs do not crash");
  arena_free(&a);
  return failed != 0;
}
