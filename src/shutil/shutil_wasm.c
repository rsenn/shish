#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include <stdlib.h>

#include "../sh.h"
#include "../../lib/stralloc.h"

int sh_argc;
char** sh_argv;
const char* sh_name = "shutil";
int sh_no_position = 0;
int sh_interactive = 0;

jmp_buf shutil_syntax_error;

/* the last error as JSON, one allocation reused for the module's life */
stralloc shutil_err;

void
shutil_begin(void) {
  shutil_fd_init();
  shutil_err.len = 0;
}

SHUTIL_EXPORT
void
shutil_free(char* p) {
  free(p);
}

#ifdef __EMSCRIPTEN__
/* never invoked (INVOKE_RUN=0, no callMain from the JS side) -- callers
 * use cwrap() on the shutil_* exports directly. Emscripten
 * still wants a main to link against. */
int
main(void) {
  return 0;
}
#endif
#endif
