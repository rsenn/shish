#include "builtin_config.h"

#if BUILTIN_SOURCE

#include "../builtin.h"
#include "../fd.h"
#include "../fdstack.h"
#include "../sh.h"
#include "../../lib/shell.h"
#include "../source.h"
#include "../exec.h"
#include "../../lib/alloc.h"
#include "../../lib/str.h"
#include "../../lib/path.h"
#include "../var.h"
#include "../eval.h"
#include "../../lib/windoze.h"
#include <sys/stat.h>
#if WINDOWS_NATIVE
#include <io.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* a directory is "readable" too and must not end the search */
static int
source_readable(const char* path, void* arg) {
  struct stat st;

  (void)arg;
  return access(path, R_OK) == 0 && stat(path, &st) == 0 && !S_ISDIR(st.st_mode);
}

/* Search PATH for a readable file (for dot/source builtin).
 * Unlike exec_path, this checks for R_OK not X_OK, on anything but a directory.
 * Returns allocated path or NULL. */
static char*
source_search_path(const char* name) {
  const char* vpath = var_value("PATH", NULL);
  char path[PATH_MAX];

  if(!vpath)
    return NULL;

  if(path_search(path, sizeof(path), vpath, str_len(vpath), name, str_len(name), source_readable, NULL))
    return str_dup(path);

  return NULL;
}

/* put the caller's positional parameters back, freeing the ones "." made */
static void
source_restoreargs(struct arg* old, int olda, int newargs) {
  if(newargs)
    sh_setargs(NULL, 0);

  sh_popargs(old);
  sh->arg.a = olda;
}

/* source shell script
 * ----------------------------------------------------------------------- */
const char help_source[] = "    Read and run commands from a file in the current shell.\n"
                           "\n"
                           "    file            script to read and run\n"
                           "    arguments       positional parameters ($1, $2, ...) while running\n";

int
builtin_source(int argc, char* argv[]) {
  const char* fname;
  const char* path_to_open;
  char* searched_path = NULL;
  struct fd src;
  struct source in;
  struct arg oldarg;
  struct eval e;
  struct stat st;
  int ret;
  int olda = 0, newargs = 0;

  if(shell_getopt(argc, argv, "") > 0)
    return builtin_invopt(argv);

  if((fname = argv[shell_optind]) == NULL) {
    builtin_errmsg(argv, "filename argument required", NULL);
    return EXIT_ERROR;
  }

  /* If filename contains no slash, search PATH (POSIX requirement) */
  if(path_isname(fname, str_len(fname))) {
    if((searched_path = source_search_path(fname)))
      path_to_open = searched_path;
    else
      path_to_open = fname; /* Will fail with "not found" */
  } else {
    path_to_open = fname;
  }

  ret = source_file(&in, &src, path_to_open);
  in.mode |= SOURCE_VERBOSE;

  if(!ret) {
    /* the frame "return" targets */
    eval_push(&e, E_ROOT | E_SOURCE);
    e.jump = 1;

    olda = sh->arg.a;
    sh_pushargs(&oldarg);

    /* without operands "." leaves $@ alone; with them it replaces it for the file's duration */
    if(argv[shell_optind + 1]) {
      sh->arg.a = 0;
      sh_setargs(&argv[shell_optind + 1], 1);
      newargs = 1;
    }

    sh_loop();

    /* "return": a pending break/continue stays, it is for the caller */
    if(EVAL_UNWINDING() && eval_pending.target == &e) {
      sh->exitcode = eval_pending.value;
      eval_pending_clear();
    }

    source_restoreargs(&oldarg, olda, newargs);
    ret = sh->exitcode;

    /* an empty script yields 0, not the caller's $? */
    if(stat(path_to_open, &st) == 0 && st.st_size == 0)
      ret = sh->exitcode = 0;

    eval_pop(&e);
  } else {
    ret = 1;
    source_popfd(&src);

    if(searched_path)
      alloc_free(searched_path);

    /* file not found: a special-builtin error, the one status of "."
       that exec_command() still treats as fatal */
    if(!sh_interactive && !exec_via_command)
      sh_raise_exit(ret);

    return ret;
  }

  source_popfd(&src);

  if(searched_path)
    alloc_free(searched_path);

  return ret;
}
#endif /* BUILTIN_SOURCE */
