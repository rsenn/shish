#include "builtin_config.h"

#if BUILTIN_EXEC

#include "../fd.h"
#include "../eval.h"
#include "../sh.h"
#include "../builtin.h"
#include "../exec.h"
#include "../../lib/shell.h"
#include <errno.h>

/* exec built-in
 *
 * ----------------------------------------------------------------------- */
const char help_exec[] = "    Replace the shell process with a command.\n"
                         "\n"
                         "    -a name         set argv[0] to name instead of cmd\n"
                         "    cmd             command to replace the shell process with\n"
                         "    args            arguments passed to cmd\n"
                         "\n"
                         "    With no cmd, does nothing (any redirections given still apply,\n"
                         "    persisting in the current shell).\n";

int
builtin_exec(int argc, char* argv[]) {
  int c, nullenv = 0, dash = 0;
  char* argv0 = NULL;
  struct command cmd;

  /* check options, -l for login dash, -c for null env, -a to set argv[0] */
  while((c = shell_getopt(argc, argv, "cla:")) > 0) {
    switch(c) {
      case 'c': nullenv = 1; break;
      case 'l': dash = 1; break;
      case 'a': argv0 = shell_optarg; break;
      default: return builtin_invopt(argv);
    }
  }

  /* TODO*/
  (void)dash;
  (void)nullenv;

  /* no arguments? return now! */
  if(argv[shell_optind] == NULL)
    return 0;

  /* look up the command and exec if found */
  cmd = exec_hash(argv[shell_optind], H_FUNCTION);

  if(cmd.ptr) {
    /* command name was set, replace argv[shell_optind] */
    if(argv0)
      argv[shell_optind] = argv0;

    /* try to exec */
    {
      int ret = exec_command(&cmd, argc - shell_optind, &argv[shell_optind], 1);

      /* in a subshell "exec" raises "exit" instead of ending the process */
      if(EVAL_UNWINDING())
        return ret;
    }
  }

  /* at this point the exec stuff failed - POSIX requires exec to exit
     the shell with the appropriate error code when it fails to execute
     a command (not a redirection error, which is handled elsewhere) */
  {
    int saved_errno = exec_lasterrno;
    errno = saved_errno;
    sh_error_errno(argv[shell_optind]);
    errno = saved_errno;
    sh_raise_exit(exec_error());
    return exec_error();
  }

  /* should not reach here */
  return 1;
}
#endif /* BUILTIN_EXEC */
