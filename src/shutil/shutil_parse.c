#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../fd.h"
#include "../parse.h"
#include "../source.h"
#include "../tree.h"

/* parses src[0..len) whole into *script, NULL for an empty one.
 * 0 on a syntax error (details: shutil_error()).
 * ----------------------------------------------------------------------- */
int
shutil_parse(const char* src, size_t len, union node** script) {
  struct fd fd;
  struct source in;

  source_buffer(&in, &fd, src, len);
  *script = parse_program();
  source_popfd(&fd);

  if(!parse_aborted)
    return 1;

  if(*script)
    tree_free(*script);

  *script = 0;
  return 0;
}
#endif
