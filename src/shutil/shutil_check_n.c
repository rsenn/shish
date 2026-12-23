#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../harness.h"
#include "../parse.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../source.h"
#include "../../lib/buffer.h"

/* the gate as a pure call: parse src[0..len), run the scan, return the verdict as JSON
 * (malloc'd, NUL-terminated, free with shutil_free) -- exactly the object --ast-harness prints
 * after its RS byte:
 *
 *   {"harness":"confirm","ast":[..],"blocked":[{"command","reason"}],"script":".."}
 *   {"harness":"ok","ast":[..]}                      nothing blocked
 *
 * 0 on a syntax error (details: shutil_error()) and for a non-empty policy: only the built-in
 * rule exists, so a policy this build cannot enforce must not be silently ignored.
 *
 *   const char*  src         shell text
 *   size_t       len         its length
 *   const char*  policy      0 or empty = the built-in rule (recursive rm on root)
 *   size_t       policy_len  its length
 * ----------------------------------------------------------------------- */
SHUTIL_EXPORT
char*
shutil_check_n(const char* src, size_t len, const char* policy, size_t policy_len) {
  struct fd fd;
  struct source srcbuf;
  union node* list;
  stralloc reasons, text, out;
  buffer b;

  shutil_begin();

  if(policy && policy_len) {
    shutil_fail_at("policy not supported", 20, 0, 0);
    return 0;
  }

  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&srcbuf);
  fd_string(&fd, src, len);

  if(setjmp(shutil_syntax_error)) {
    source_popfd(&fd);
    return 0;
  }

  list = parse_program();
  source_popfd(&fd);

  stralloc_init(&reasons);
  stralloc_init(&text);
  stralloc_init(&out);

  if(harness_scan(list, &reasons))
    tree_cat(list, &text);

  buffer_tosa(&b, &out);
  harness_json(&b, list, &reasons, &text);
  buffer_flush(&b);
  stralloc_nul(&out);

  stralloc_free(&reasons);
  stralloc_free(&text);
  return out.s;
}
#endif
