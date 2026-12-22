#include "../sh.h"
#include "../trace.h"
#include "../source.h"
#include "../trap.h"
#include "builtin_config.h"

int sh_async_exit = 0;

/* status for a forked child (background job, pipeline member) about to exit(): runs the
   EXIT trap the child itself set, never the one it inherited from the shell that forked it
 * ----------------------------------------------------------------------- */
int
sh_child_exit(int status) {
  if(sh_child && trap_exit_set_here())
    return trap_exit(status);

  return status;
}

/* exits current subshell, never returns!
 * ----------------------------------------------------------------------- */
void
sh_exit(int retcode) {
  TRACE(TRACE_SH, "exit", trace_int("code", retcode), trace_int("child", sh_child));

#if BUILTIN_TRAP
  /* "exit N" inside the EXIT trap ends the process right here with N */
  if(trap_exit_running()) {
    if(source)
      source_pop();

    exit(retcode);
  }

  /* sh_child (sh_forked.c) marks a process that was fork()'d off to
     run one job/pipeline-stage and will simply _exit() once this
     call returns -- not the real shell exiting, so the parent's EXIT
     trap must not run here too (it still runs, once, in the actual
     top-level shell when its own sh_exit() call reaches this point). */
  if(!sh_child)
    trap_exit(retcode);
#endif

  if(source)
    source_pop();

  exit(retcode);
}
