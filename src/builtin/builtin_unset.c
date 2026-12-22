#include "builtin_config.h"

#if BUILTIN_UNSET

#include "../builtin.h"
#include "../eval.h"
#include "../../lib/shell.h"
#include "../../lib/str.h"
#include "../../lib/uint32.h"
#include "../parse.h"
#include "../var.h"
#include "../sh.h"
#include "../tree.h"
#include "../exec.h"
extern union node* functions;

static inline union node**
find_function(const char* name) {
  union node** nptr = &functions;

  for(nptr = &functions; *nptr; nptr = tree_next(nptr)) {
    struct nfunc* fn = &(*nptr)->nfunc;

    if(!str_diff(fn->name, name))
      return nptr;
  }

  return 0;
}

/* unset built-in
 *
 * ----------------------------------------------------------------------- */
const char help_unset[] = "    Unset variables or functions.\n"
                          "\n"
                          "    -f              treat each name as a function\n"
                          "    -v              treat each name as a variable\n"
                          "    name            variable or function to unset (variable first;\n"
                          "                    a function only if no such variable exists)\n";

int
builtin_unset(int argc, char* argv[]) {
  int c, fun = 0, var = 0, ret = 0;
  char** argp;

  /* check options, -n for unexport, -p for output */
  while((c = shell_getopt(argc, argv, "fv")) > 0) {
    switch(c) {
      case 'f': fun = 1; break;
      case 'v': var = 1; break;
      default: return builtin_invopt(argv);
    }
  }

  argp = &argv[shell_optind];

  /* unset each argument */
  for(; *argp; argp++) {
    if(fun && !parse_isfuncname(*argp)) {
      builtin_errmsg(argv, *argp, "not a valid function name");
      continue;
    }

    if(var && !var_valid(*argp)) {
      builtin_errmsg(argv, *argp, "not a valid variable name");
      ret = 1; /* as bash: report it, carry on with the other names */
      continue;
    }

    if(!fun) {
      struct var* v;

      /* check if variable exists and is readonly */
      if((v = var_search(*argp, NULL)) != NULL && (v->flags & V_READONLY)) {
        builtin_errmsg(argv, *argp, "readonly variable");

        if(!sh_interactive)
          sh_raise_exit(1);

        return 1;
      }

      if(var_unset(*argp))
        continue;
    }

    if(!var) {
      union node** nptr;

      if((nptr = find_function(*argp))) {
        union node* fn = *nptr;
        uint32 h;
        struct exechash* e;

        *nptr = fn->next;
        exec_function_retire(fn);

        /* Invalidate exec_hash cache for this function name.
           Without this, type/eval will still find the stale cached
           entry pointing at the freed function body. */
        e = exec_lookup(*argp, &h);
        if(e)
          e->mask = -1;

        continue;
      }

      /* neither a variable nor a function can have this name */
      if(!fun && !var_valid(*argp)) {
        builtin_errmsg(argv, *argp, "not a valid variable name");
        ret = 1;
      }
    }
  }

  return ret;
}
#endif /* BUILTIN_UNSET */
