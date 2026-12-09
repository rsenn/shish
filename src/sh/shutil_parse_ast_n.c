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
 *   loc_mode: 0 = "loc" (file:line:col string) only [default]
 *             1 = "range" ([start, end) byte offsets) only
 *             2 = both
 */
SHUTIL_EXPORT
char*
shutil_parse_ast_n(const char* src, size_t len, int loc_mode) {
  struct fd fd;
  struct source srcbuf;
  struct parser p;
  enum tok_flag tok;
  union node *script = 0, **nptr = &script;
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

  parse_init(&p, P_DEFAULT);

  for(;;) {
    union node* list;

    p.pushback = 0;
    tok = parse_gettok(&p, P_DEFAULT);

    if(tok & T_EOF)
      break;

    p.pushback++;
    parse_lineno = source->position.line;

    list = parse_list(&p);
    nptr = tree_append(nptr, list);

    if(!(p.tok & (T_NL | T_SEMI | T_BGND)) && p.tok != T_EOF)
      parse_error(&p, 0);
  }

  source_popfd(&fd);

  stralloc_init(&sa);
  buffer_tosa(&b, &sa);

  if(script) {
    ast_init(&a, &b, 2);
    a.loc = loc_mode != 1;
    a.range = loc_mode != 0;
    a.no_position = sh_no_position;
    ast_list(&a, script);
    buffer_putc(&b, '\n');
  }

  buffer_flush(&b);
  stralloc_nul(&sa);
  return sa.s;
}
#endif
