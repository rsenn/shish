#include "../harness.h"
#include "../shutil/shutil.h"

#ifdef HARNESS_REACTOR
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../var.h"
#include "../program.h"
#include "../../lib/shell.h"
#include "../../lib/str.h"

extern char** environ;

/* the shell's one-time start, the part of main() a library caller needs: fd table, shell name,
 * the environment, sh_init(). Variables, functions and the cwd live on in the instance afterwards.
 */
void
harness_begin(void) {
  static int ready = 0;
  static char argv0[] = PROGRAM_NAME;
  static char* argv[] = {argv0, 0};
  int c;
  struct var* envvars;

  shutil_begin();

  if(ready)
    return;
  ready = 1;

  sh_argv0 = argv0;
  sh_argv = argv + 1;
  sh_argc = 0;

  shell_init(fd_err->w, PROGRAM_NAME);
  sh_name = shell_name;

  for(c = 0; environ && environ[c]; c++)
    ;

  envvars = alloc(sizeof(struct var) * (c + 1));

  for(c = 0; environ && environ[c]; c++)
    var_import(environ[c], V_EXPORT, &envvars[c]);

  var_setv("SHELL", argv0, str_len(argv0), V_EXPORT);
  sh_init();
}
#endif
