#ifdef HAVE_CONFIG_H
#include "config.h"
#include "../trace.h"
#endif
#include "../../lib/windoze.h"
#if !WINDOWS_NATIVE
#include <termios.h>
#endif
#include <unistd.h>
#include "../job.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../term.h"
#include "../../lib/wait.h"
#include <signal.h>
#include <errno.h>
#if !WINDOWS_NATIVE
#include <sys/select.h>
#endif
#include <sys/time.h>
#include "../../lib/sig.h"
#include "builtin_config.h"

#if BUILTIN_TRAP
#include "../trap.h"
#endif

int job_wait_interruptible, job_wait_sig;

/* record what happened to children meanwhile, and continue any that stopped:
 * for the "$(...)" output read in fdstack_data(), where SIGCHLD is blocked
 * and a stopped child would hold the pipe open forever
 * ----------------------------------------------------------------------- */
void
job_resume_stopped(void) {
  pid_t pid;
  int st;

  while((pid = wait_nohang_untraced(&st)) > 0) {
    job_signal(pid, st);

    if(WAIT_IF_STOPPED(st))
      kill(pid, SIGCONT);
  }
}
extern int expand_cmdsub_depth;

/* waits for a job to terminate
 * ----------------------------------------------------------------------- */
int
job_wait(struct job* j, pid_t pid, int* status) {
  int ret = 0, s;
  size_t i;

  TRACE(TRACE_JOB, "wait", trace_int("id", j ? j->id : 0), trace_int("pgrp", j ? j->pgrp : 0), trace_int("pid", pid));
  /* bail-out bound for the retry loop below, in case wait_pid() and
     the async SIGCHLD handler both keep finding nothing (e.g. an
     unrelated bug loses track of a process entirely) -- 5000 * 1ms is
     ~5s, generous for a real race but short enough not to hang the
     shell indefinitely on a genuine bug elsewhere */
  int spins = 5000;
#if BUILTIN_TRAP
  int traps_before = trap_run_count;
#endif

  if(j) {
    for(;;) {
      size_t remaining = 0;
      int stopped = 0;

#if BUILTIN_TRAP
      /* check on every pass, not just after a failed/interrupted
         wait_pid() below -- a trap's signal can just as easily have
         already been delivered (and trap_relay() already run) before
         this loop ever got here at all, e.g. a synchronous "kill -TERM
         $$" immediately followed by a command that blocks here: the
         subsequent wait_pid() call has nothing to interrupt in that
         case (the signal was already fully handled), so it just
         blocks normally until the child exits and returns success on
         its very first call, without ever reaching the "nothing
         found" branch this same dispatch call also lives in below. */
      trap_run_pending();

      if(job_wait_interruptible && trap_run_count != traps_before) {
        job_wait_sig = trap_run_sig;
        return 0;
      }
#endif

      /* the SIGCHLD handler (sh_onsig() -> wait_nohang() ->
         job_signal()) can race ahead of us and reap a process on its
         own -- a real race for a child that exits fast, e.g. "cmd &"
         immediately followed by "wait": the child can be long gone
         (and its status already recorded here via job_signal(), same
         as our own reap below does) before we ever get to try
         wait_pid() ourselves. Recompute what's still outstanding from
         procs[].status on every pass, rather than trying to reap
         everything ourselves and losing whatever the handler already
         got to first (confirmed: "cmd & wait; echo $?" always printed
         0 this way, regardless of cmd's real exit status). */
      for(i = 0; i < j->nproc; i++) {
        if(j->procs[i].status == -1) {
          remaining++;
        } else {
          *status = j->procs[i].status;

          if(WAIT_IF_STOPPED(j->procs[i].status))
            stopped = 1;
        }
      }

      /* a process stopping (Ctrl-Z, or an explicit "kill -STOP") isn't
         "done" -- hand control back to the caller right away instead
         of blocking until it eventually exits, the same way a real
         shell's job control does; fg/bg can resume it later */
      /* a command substitution cannot be fg'd or bg'd, so a child that
         stops inside one is continued here and waited for again */
      if(stopped && expand_cmdsub_depth) {
        for(i = 0; i < j->nproc; i++)
          if(j->procs[i].status != -1 && WAIT_IF_STOPPED(j->procs[i].status)) {
            if(j->pgrp)
              killpg(j->pgrp, SIGCONT);
            else
              kill(j->procs[i].pid, SIGCONT);

            j->procs[i].status = -1;
          }

        continue;
      }

      if(stopped)
        break;

      if(remaining == 0)
        break;

      /* only ask to be woken on a stop too (WUNTRACED) in interactive
         job-control mode -- a script isn't going to fg/bg anything, so
         there's no reason to make its wait() sensitive to a stop it
         has no way to act on */
      /* j->pgrp is only a real process group when job control actually
         put this job's members into one of their own (job_fork.c,
         gated on sh->opts.monitor) -- left at 0 otherwise, since a
         non-interactive script keeps every job's members in shish's
         own process group instead (matching bash; see job_fork.c).
         Falling back to just j->procs[0].pid here would only ever
         reap the pipeline's *first* member, leaving every other
         member's status stuck at -1 forever for a 2+-process job with
         no real group to wait on -- fall back to "any child" instead,
         same as the SIGCHLD handler's own wait_nohang() already does;
         job_signal() below records whichever pid actually came back
         against the matching job regardless of which job_wait() call
         happened to reap it, so this is safe even with other
         background jobs concurrently outstanding. */
#if !WINDOWS_NATIVE
      /* set -b: a SIGCHLD restarts the blocking wait, so sleep on the self-pipe instead and
         report a finished background job at once, not before the next prompt */
      if(sh->opts.notify && sh->opts.monitor && sh_interactive && job_sigfd[0] >= 0) {
        fd_set rfds;
        struct timeval tv = {0, 100000};
        char drain[64];
        pid_t pid;

        FD_ZERO(&rfds);
        FD_SET(job_sigfd[0], &rfds);

        if(select(job_sigfd[0] + 1, &rfds, 0, 0, &tv) > 0)
          while(read(job_sigfd[0], drain, sizeof(drain)) > 0)
            ;

        /* SIGCHLD can be blocked here: reap what has ended, ours or not */
        ret = 0;

        while((pid = wait_nohang_untraced(&s)) > 0) {
          if(job_bypid(pid) == j) {
            ret = pid;
            break;
          }

          job_signal(pid, s);
        }

        if(job_signaled) {
          struct job* prev = job_waiting;

          job_waiting = j;
          job_update();
          job_waiting = prev;
          buffer_flush(fd_err->w);
        }

        if(ret <= 0)
          continue;
      } else
#endif
      ret = (sh->opts.monitor ? wait_pid_untraced : wait_pid)(j->pgrp ? -j->pgrp : -1, &s);

      if(ret > 0) {
        job_signal(ret, s);
        TRACE(TRACE_JOB, "reap", trace_int("pid", ret), trace_hex("status", s));
        *status = s;

        if(WAIT_IF_STOPPED(s))
          /* loop back around; the scan above will notice it via
             procs[].status and break out of the wait properly */
          continue;

        /* A non-interactive shell stays silent about a child ended by a signal someone
           sent on purpose (INT, PIPE, TERM, KILL, QUIT, ABRT, ...), as scripts parse stderr. It
           still reports a fault signal (SEGV, BUS, FPE, ILL, SYS). Job control reports all. */
        if(!WAIT_IF_EXITED(s)) {
          int squelch = 0;

          if(!sh->opts.monitor && WAIT_IF_SIGNALED(s)) {
            int sig = WAIT_TERMSIG(s);

            squelch = sig != SIGSEGV && sig != SIGBUS && sig != SIGFPE && sig != SIGILL && sig != SIGSYS;
          }

          if(!squelch && !job_quiet)
            job_printstatus(ret, s);
        }
      } else {
#if BUILTIN_TRAP
        /* wait_pid()/wait_pid_untraced() returning here with nothing
           reaped is also exactly how a real-signal trap (SIGINT,
           etc.) shows up: trap_relay()'s SA_NORESTART means the
           underlying wait4() actually returns (EINTR) instead of
           transparently resuming, specifically so this dispatch can
           happen promptly -- without it, a trap installed while
           blocked waiting on a long-running external command (e.g.
           gettext-tools' configure, whose autoconf-generated "trap
           ... INT" waits on real gcc invocations) wouldn't run until
           the next top-level statement, if ever. */
        trap_run_pending();

        if(job_wait_interruptible && trap_run_count != traps_before) {
          job_wait_sig = trap_run_sig;
          return 0;
        }
#endif

        /* wait_pid()/wait_pid_untraced() found nothing left to reap
           itself -- either the SIGCHLD handler beat us to everything
           (loop back around; the scan above will pick up what it
           recorded) or there really is nothing left. Either way,
           avoid spinning a tight CPU-bound loop against an async
           handler that hasn't run yet: give it a moment. */
        if(--spins <= 0)
          break;

        usleep(1000);
      }
    }

    /* pipefail: the rightmost member that failed, not just the last one */
    if(j->pipefail && !job_stopped(j)) {
      for(i = j->nproc; i-- > 0;)
        if(j->procs[i].status != -1 && WAIT_STATUS(j->procs[i].status) != 0) {
          *status = j->procs[i].status;
          break;
        }
    }

    if(sh->opts.monitor && sh_interactive && job_stopped(j)) {
      /* a process in this job just stopped rather than exited -- tell
         the user and leave the job in job_list (job_done() below
         already excludes a stopped job) so a later "fg"/"bg" can
         resume it */
      if(term_output)
        term_erase();

      job_banner(j, fd_err->w, JOB_STOPPED);
      j->announced = 1;
    } else if(sh->opts.monitor && sh_interactive && j->bgnd && job_done(j)) {
      /* The "[id]+ Done command" job-completion banner is for
         interactive use only; suppress it in scripts so configure's
         stderr stays clean. It's also only meaningful for a job that
         was actually backgrounded ("cmd &") -- a foreground pipeline
         (including one run internally just to capture a command
         substitution's output, which never had a ->command string
         set at all, hence "(null)") isn't something the user asked to
         be notified about finishing; they were already watching it,
         or for a substitution, never saw it as a job in the first
         place. */

      /* whatever's on the current line (a prompt, in-progress typing)
         isn't ours to print over -- clear it and move to column 1
         first, matching what sh_onsig()'s SIGCHLD handler already does
         before anything it prints */
      if(term_output)
        term_erase();

      job_banner(j, fd_err->w, JOB_DONE);
    }

#if !WINDOWS_NATIVE
    /* "sh -m" on a script: the job (own process group) held the terminal;
       take it back for the shell's group now it finished or stopped */
    if(sh->opts.monitor && !sh_interactive && job_terminal >= 0) {
      sig_block(SIGTTOU);
      tcsetpgrp(job_terminal, getpgrp());
      sig_unblock(SIGTTOU);
    }
#endif

    if(job_done(j))
      job_free(j);

  } else {
    /* wait for the last process in the group to terminate */
    ret = wait_pid(pid, status);
  }

  if(job_pgrp != sh_pid) {
    if(fd_ok(job_terminal)) {
#if !WINDOWS_NATIVE
      /* SIGTTOU: a script shell does not ignore it, and a process that is
         not in the foreground group is stopped by tcsetpgrp() otherwise */
      sig_block(SIGTTOU);

      if(sh_interactive) {
        setpgid(sh_pid, sh_pid);
        tcsetpgrp(job_terminal, sh_pid);
      } else {
        /* "sh -m" on a script keeps the group it was started in */
        tcsetpgrp(job_terminal, getpgrp());
      }

      sig_unblock(SIGTTOU);
#endif
    }
  }

  TRACE_RET(TRACE_JOB, "wait", trace_int("pid", ret), trace_hex("status", status ? *status : 0));

  return ret;
}
