#include "builtin_config.h"

#if BUILTIN_EXPORT

#include "../builtin.h"
#include "../eval.h"
#include "../../lib/shell.h"
#include "../../lib/str.h"
#include "../var.h"
#include "../sh.h"
#include "../vartab.h"

/* export built-in
 *
 * ----------------------------------------------------------------------- */
const char help_export[] = "    Mark variables for export to child process environments.\n"
                           "\n"
                           "    -n              remove the export attribute instead of setting it\n"
                           "    -p              print every exported variable as 'export NAME=VALUE'\n"
                           "    name            variable to export (defined in the shell if unset)\n"
                           "    name=value      assign then export the variable\n";

int
builtin_export(int argc, char* argv[]) {
  int c, clear = 0, print = 0, status = 0;
  char** argp;

  /* check options, -n for unexport, -p for output */
  while((c = shell_getopt(argc, argv, "np")) > 0) {
    switch(c) {
      case 'n': clear = 1; break;
      case 'p': print = 1; break;
      default: return builtin_invopt(argv);
    }
  }

  argp = &argv[shell_optind];

  /* print all exported variables, suitable for re-input */
  if(*argp == NULL || print) {
    vartab_print(V_EXPORT);
    return 0;
  }
  /* export each argument */
  for(; *argp; argp++) {
    if(!var_valid(*argp)) {
      builtin_errmsg(argv, *argp, "not a valid identifier");
      status = 1;
      continue;
    }

    /* if there is a = we assign the variable first */
    if((*argp)[str_chr(*argp, '=')]) {
      struct var* v;

      /* special builtin: a readonly assignment exits a non-interactive shell */
      if((v = var_search(*argp, NULL)) != NULL && (v->flags & V_READONLY)) {
        builtin_errmsg(argv, *argp, "readonly variable");

        if(!sh_interactive)
          sh_raise_exit(1);

        return 1;
      }

      var_copys(*argp, V_EXPORT);
    }

    /* and now apply the export flag change */
    var_chflg(*argp, V_EXPORT, !clear);
  }

  return status;
}
#endif /* BUILTIN_EXPORT */
