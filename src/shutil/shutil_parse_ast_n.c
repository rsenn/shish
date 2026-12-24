#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../ast.h"
#include "../tree.h"
#include "../../lib/buffer.h"

/* parses src[0..len) into the debug/JSON AST (see ast_node.c), returning the JSON text
 * (malloc'd, NUL-terminated, free with shutil_free), or 0 on a syntax error (details:
 * shutil_error()). The AST goes straight into a stralloc, no file.
 *
 *   loc_mode: 0 = none  - no location info
 *             1 = "loc" (file:line:col string) only [default]
 *             2 = "range" ([start, end) byte offsets) only
 *             3 = both
 */
SHUTIL_EXPORT
char*
shutil_parse_ast_n(const char* src, size_t len, int loc_mode) {
  union node* script;
  stralloc sa;
  buffer b;
  struct ast a;

  shutil_begin();

  if(!shutil_parse(src, len, &script))
    return 0;

  stralloc_init(&sa);
  buffer_tosa(&b, &sa);

  if(script) {
    ast_init(&a, &b, 2);
    a.loc = loc_mode & 1;
    a.range = loc_mode >> 1 & 1;
    ast_list(&a, script);
    buffer_putc(&b, '\n');
  }

  buffer_flush(&b);
  stralloc_nul(&sa);
  return sa.s;
}
#endif
