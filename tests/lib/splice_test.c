/* sh_splice unit test (BUILD_AST_HARNESS); prints "<what>: OK|FAIL", exits non-zero on any FAIL */
#define AST_HARNESS 1
#include "../../src/sh/sh_splice.c"
#include <stdio.h>
#include <string.h>

static int failed;

static void
check(int ok, const char* what) {
  printf("%s: %s\n", what, ok ? "OK" : "FAIL");
  failed |= !ok;
}

/* splice s with the given edits, compare with want ("" + rc != 0: rejected) */
static void
run(const char* s, const struct sh_edit* e, size_t ne, int rc, const char* want, const char* what) {
  stralloc out;
  int r;

  stralloc_init(&out);
  r = sh_splice(&out, s, strlen(s), e, ne);
  check(r == rc && (rc ? out.len == 0 : out.len == strlen(want) && !memcmp(out.s, want, out.len)), what);
  stralloc_free(&out);
}

int
main(void) {
  const char* s = "echo hello; rm -rf /";
  struct sh_edit one[] = {{12, 20, ":", 1}};
  struct sh_edit two[] = {{0, 4, "printf", 6}, {12, 20, ":", 1}};
  struct sh_edit ins[] = {{4, 4, "!", 1}};
  struct sh_edit del[] = {{10, 20, "", 0}};
  struct sh_edit unsorted[] = {{12, 20, ":", 1}, {0, 4, "x", 1}};
  struct sh_edit overlap[] = {{0, 8, "a", 1}, {6, 10, "b", 1}};
  struct sh_edit past[] = {{12, 99, ":", 1}};
  struct sh_edit backwards[] = {{8, 4, "x", 1}};

  run(s, one, 1, 0, "echo hello; :", "replace only the rm -rf / node");
  run(s, two, 2, 0, "printf hello; :", "two edits, text length changes");
  run(s, ins, 1, 0, "echo! hello; rm -rf /", "empty range inserts");
  run(s, del, 1, 0, "echo hello", "empty text deletes");
  run(s, one, 0, 0, s, "no edits copies the script");
  run(s, unsorted, 2, -1, "", "unsorted edits are rejected");
  run(s, overlap, 2, -1, "", "overlapping edits are rejected");
  run(s, past, 1, -1, "", "an edit past the end is rejected");
  run(s, backwards, 1, -1, "", "end before start is rejected");
  return failed;
}
