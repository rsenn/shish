#include "../trace.h"
#include "../job.h"
#include "../interrupt.h"
#include "../sh.h"
#if !WINDOWS_NATIVE
#include <signal.h>
#include <sys/wait.h>
#endif

/* signal job exiting
 * ----------------------------------------------------------------------- */
struct job*
job_signal(pid_t pid, int status) {
  struct job* j;

  if((j = job_bypid(pid))) {
    for(size_t i = 0; i < j->nproc; i++) {
      struct proc* p = &j->procs[i];

      if(p->pid == pid) {
        p->status = status;

        TRACE_DEFER(TRACE_JOB, "signal", "pid", pid);

        /* a foreground child killed by Ctrl-C ends the running list too, as with a builtin */
#if !WINDOWS_NATIVE
        if(sh_interactive && !sh_subshell && !j->bgnd && WIFSIGNALED(status) && WTERMSIG(status) == SIGINT)
          sh_interrupt_catch(SIGINT);
#endif

        job_signaled = true;
        return j;
      }
    }
  }

  return 0;
}
