#include "../fd.h"
#include "../trace.h"
#include "../fdtable.h"
#include "../eval.h"
#include "../job.h"
#include "../tree.h"
#include "../sh.h"

/* evaluate a node the same way eval_node() does, except that a
 * backgrounded compound command ("{ cmd; } &", "(cmd) &", ...) forks
 * and returns immediately instead of running in-process, exactly like
 * a backgrounded simple command already does (see
 * eval_simple_command.c's X_NOWAIT path). Every caller that walks a
 * chain of sibling nodes (a plain command list, or the pipeline-free
 * and-or-list chain built by parse_list()) needs this instead of a
 * bare eval_node() call, or a bgnd compound sitting anywhere but the
 * chain's sole node silently runs synchronously.
 * ----------------------------------------------------------------------- */
int
eval_node_bgnd(struct eval* e, union node* node) {
  int ret;
  pid_t pid;
  struct job* job;

  if(node->id == N_SIMPLECMD || !node->ncmd.bgnd)
    return eval_node(e, node);

  job = job_new(1);
  job->bgnd = 1;
  pid = job_fork(job, 0, 1);
  TRACE(TRACE_EVAL, "background", trace_kind("kind", node->id), trace_int("pid", pid));

  if(pid == -1) {
    job_free(job);
    return 1;
  }

  if(pid == 0) {
    /* this child is the background job: run the node as a foreground command
       inside it, or a pipeline just forks its members and exits, orphaning
       them ("wait" returns at once, their status is lost) */
    node->ncmd.bgnd = 0;
    ret = eval_node(e, node);

    if(EVAL_UNWINDING() && (eval_pending.kind == J_RETURN || eval_pending.kind == J_EXIT))
      ret = eval_pending.value;

    exit(sh_child_exit(ret));
  }

  /* the "[id] pid" banner is interactive-use-only, same as job_wait.c's
     Done/Stopped banners (see its own comment) -- printing it
     unconditionally polluted the stderr of any non-interactive script
     that backgrounds anything, e.g. autoconf-generated configure
     scripts (job-start-banner-printed-noninteractively). */
  if(job_monitor() && sh_interactive)
    job_banner(job, fd_err->w, JOB_START);

  return 0;
}
