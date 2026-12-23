#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include <stdlib.h>

#include "../fd.h"
#include "../fdtable.h"
#include "../source.h"
#include "../parse.h"
#include "../tree.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"

extern const char* tree_separator;

/* formats src[0..len), returning the reformatted script (malloc'd, NUL-terminated, free with
 * shutil_free), or 0 on a syntax error (details: shutil_error()). */
SHUTIL_EXPORT
char*
shutil_format_n(const char* src, size_t len) {
  struct fd fd;
  struct source srcbuf;
  struct parser p;
  stralloc cmd, out;
  enum tok_flag tok;
  char* result;

  shutil_begin();

  tree_separator = "  ";

  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&srcbuf);
  fd_string(&fd, src, len);

  /* a syntax error longjmps here via the parse_exit_hook (parse_error()
   * never returns in that case) instead of exiting the WASM runtime
   * or pulling in sh_exit()'s interpreter machinery. */
  if(setjmp(shutil_syntax_error)) {
    source_popfd(&fd);
    return 0;
  }

  stralloc_init(&cmd);
  stralloc_init(&out);
  parse_init(&p, P_COMMENT);

  while(!(((tok = parse_gettok(&p, P_DEFAULT)) & T_EOF))) {
    union node* list;
    stralloc* sa = tok == -2 ? &p.sa : &cmd;

    if(tok >= 0) {
      p.pushback++;
      parse_lineno = source->position.line;

      list = parse_list(&p);
      stralloc_zero(&cmd);

      if(list)
        tree_cat(list, &cmd);

      if(!(p.tok & (T_NL | T_SEMI | T_BGND)) && p.tok != T_EOF)
        parse_error(&p, 0);

      if(p.tok & (T_NL | T_SEMI | T_BGND))
        p.pushback = 0;
    }

    stralloc_cat(&out, sa);
    stralloc_catc(&out, '\n');
  }

  source_popfd(&fd);
  stralloc_free(&cmd);

  result = malloc(out.len + 1);

  if(out.len)
    byte_copy(result, out.len, out.s);

  result[out.len] = 0;
  stralloc_free(&out);
  return result;
}
#endif
