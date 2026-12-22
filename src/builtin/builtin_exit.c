#include "builtin_config.h"

#if BUILTIN_EXIT

#include "../fd.h"
#include "../eval.h"
#include "../sh.h"
#include "../../lib/scan.h"

/* exit built-in
 *
 * ----------------------------------------------------------------------- */
const char help_exit[] = "    Exit the shell.\n"
                         "\n"
                         "    exitcode        status to exit with (default: the last command's)\n";

#include "../trap.h"

int
builtin_exit(int argc, char* argv[]) {
  int status = 0;

  if(argc > 1)
    scan_int(argv[1], &status);
  else
    status = trap_exit_running() ? trap_exit_pending() : sh->exitcode;

  status &= 0xff;

  sh_raise_exit(status);
  return status;
}
#endif /* BUILTIN_EXIT */
