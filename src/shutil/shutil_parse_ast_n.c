#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../source.h"
#include "../parse.h"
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
  struct fd fd;
  struct source srcbuf;
  union node* script;
  stralloc sa;
  buffer b;
  struct ast a;

  shutil_begin();

  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&srcbuf);
  fd_string(&fd, src, len);

  /* see the matching comment in shutil_format_n(). */
  if(setjmp(shutil_syntax_error)) {
    source_popfd(&fd);
    return 0;
  }

  script = parse_program();

  source_popfd(&fd);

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
