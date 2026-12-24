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
  char* result;

  shutil_begin();

  tree_separator = "  ";

  source_buffer(&srcbuf, &fd, src, len);

  stralloc_init(&cmd);
  stralloc_init(&out);
  parse_init(&p, P_COMMENT);

  while(parse_more(&p)) {
    union node* list;
    stralloc* sa = p.tok == -2 ? &p.sa : &cmd;

    if(p.tok >= 0) {
      parse_lineno = source->position.line;

      list = parse_list(&p);
      stralloc_zero(&cmd);

      if(list)
        tree_cat(list, &cmd);

      parse_end(&p);
    }

    stralloc_cat(&out, sa);
    stralloc_catc(&out, '\n');
  }

  source_popfd(&fd);
  stralloc_free(&cmd);
  stralloc_free(&p.sa);

  if(parse_aborted) {
    stralloc_free(&out);
    return 0;
  }

  result = malloc(out.len + 1);

  if(out.len)
    byte_copy(result, out.len, out.s);

  result[out.len] = 0;
  stralloc_free(&out);
  return result;
}
#endif
