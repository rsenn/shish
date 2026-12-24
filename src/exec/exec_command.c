#include "../builtin.h"
#include "../../lib/alloc.h"
#include "../eval.h"
#include "../exec.h"
#include "../fd.h"
#include "../interrupt.h"
#include "../fdtable.h"
#include "../harness.h"
#include "../job.h"
#include "../sh.h"
#include "../fdstack.h"
#include "../trap.h"
#include "builtin_config.h"

#include "../source.h"
#include "../../lib/shell.h"
#include "../tree.h"
#include "../trace.h"
#include "../vartab.h"

/* builtins whose nonzero status is the last command's, not a builtin error */
static int
exec_status_passthru(int (*fn)(int, char**)) {
#if BUILTIN_SOURCE
  if(fn == builtin_source)
    return 1;
#endif
#if BUILTIN_EVAL
  if(fn == builtin_eval)
    return 1;
#endif
#if BUILTIN_TRAP
  if(fn == builtin_trap)
    return 1;
#endif
  (void)fn;
  return 0;
}

/* execute a command
 * ----------------------------------------------------------------------- */
int exec_via_command; /* run by "command": a special builtin's error does not exit */

int
exec_command(struct command* cmd, int argc, char** argv, enum execflag flag) {
  int ret = 1;

  TRACE(TRACE_EXEC,
        "command",
        trace_raw("kind", exec_kind_name(cmd->id)),
        trace_str("name", argv ? argv[0] : NULL),
        trace_str("path", cmd->id == H_PROGRAM ? cmd->path : NULL),
        trace_int("argc", argc),
        trace_argv("argv", argv),
        trace_flags("flag", flag, EXECFLAG_NAMES, 2));

  int hooked = 0;

#ifdef HARNESS_MODE
  if(harness_restricted && !harness_allowed(cmd, argv))
    return harness_refuse(argv);
#endif

#ifdef HARNESS_MODE
  if(harness_pass) {
    harness_pass = 0;
  } else {
    hooked = harness_hooked();
  }
#endif

  /* H_PROGRAM handles X_NOWAIT itself below (exec_program() forks and
     registers the job); every other kind (builtin, special builtin,
     function) otherwise just runs in-process regardless of "&", which
     both isn't real backgrounding and used to crash the caller:
     eval_simple_command.c unconditionally dereferences *job_pointer
     after a bgnd command returns, assuming a job_new() happened
     somewhere in here, and for these cases nothing ever created one
     (confirmed crash: "true & echo after", job_pointer still NULL or
     stale from an earlier job). Fork here too, mirroring exactly what
     exec_program()'s X_NOWAIT branch already does. */
  if((flag & X_NOWAIT) && (cmd->id != H_PROGRAM || hooked)) {
    struct job* job = job_new(1);
    struct fdstack io;
    struct fd* pipes = NULL;
    unsigned int npipes;
    pid_t pid;

    job->bgnd = 1;

    /* a "$(...)" collects its output in a stralloc that another process cannot write to:
       the child gets a pipe in its place, drained by fdstack_data() below (as exec_program() does) */
    if((npipes = fdstack_npipes(FD_HERE | FD_SUBST))) {
      fdstack_push(&io);
      pipes = alloc(FDSTACK_ALLOC_SIZE(npipes));
      fdstack_pipe(npipes, pipes);
    }

    pid = job_fork(job, 0, 1);

    /* fork failed: job_fork() reported it; drop the childless job */
    if(pid == -1) {
      if(pipes) {
        fdstack_pop(&io);
        alloc_free(pipes);
      }

      job_free(job);
      return 1;
    }

    TRACE(TRACE_EXEC, "command.background", trace_str("name", argv ? argv[0] : NULL), trace_int("pid", pid));

    if(!pid) {
      flag &= ~X_NOWAIT;
      {
        int ret = exec_command(cmd, argc, argv, flag);

        if(EVAL_UNWINDING() && (eval_pending.kind == J_RETURN || eval_pending.kind == J_EXIT))
          ret = eval_pending.value;

        /* an EXIT trap this child set runs outside its command's own redirections */
        if(fdstack != &fdstack_root && trap_exit_set_here())
          fdstack_pop(fdstack);

        exit(sh_child_exit(ret));
      }
    }

    /* closes the child's ends of the pipes, then reads what it writes until it is done */
    if(npipes) {
      fdstack_pop(&io);
      fdstack_data();
      alloc_free(pipes);
    }

    /* interactive-use-only, see eval_node_bgnd.c's matching comment
       (job-start-banner-printed-noninteractively) */
    if(job_monitor() && sh_interactive)
      job_banner(job, fd_err->w, JOB_START);

    return 0;
  }

#ifdef HARNESS_MODE
  if(hooked)
    return harness_dispatch(argc, argv, flag);
#endif

  switch(cmd->id) {
    case H_SBUILTIN:
    case H_BUILTIN:
    case H_EXEC: {
      /* reset shell_optind for shell_getopt() inside builtins */
      shell_optind = 1;
      shell_optofs = 0;

      /* fdtable_open() only resolves a fd struct that's itself
         pending a real open() (FD_OPEN mode) -- it's a no-op for one
         that's instead a "N<&M"-style dup (FD_DUP mode) of some
         *other*, possibly still-unopened fd, which a builtin's
         stdin/stdout/stderr can easily be: a plain command's
         redirections are only ever recorded as parsed, with the real
         open()/dup2() deferred to here (eval_simple_command.c), so
         "cmd 9<in0 8<&9 ... 0<&3" leaves fd_in a dup of fd 9, which
         nothing above this ever asked to actually open. fd_dup()
         already flattened ->dup to that ultimate source, and once
         *it* is open, fd_setfd()'s fdstack_update() fans the real fd
         out to every dup sharing it (including fd_in, via the ->r/->w
         buffer pointer fd_dup() also already aliased directly to the
         source's own) -- so opening the source here is sufficient,
         with no need to also resolve fd_in itself.
         (redir-fd-chain-resolves-to-invalid-fd, fixes/89) */
      /* none of these fdtable_open() results used to be checked at
         all, so a builtin whose own redirection failed here (its real
         open() is deferred all the way to this point -- see the
         comment above) still ran anyway, using whatever fd it already
         had, and still reported whatever exit status *it* felt like
         returning: "echo foo <_no_such_file_" printed "foo" and
         reported "$?" as 0. POSIX requires the command not execute at
         all, and the shell to treat it as a failure
         (redirect-failure-does-not-block-execution-or-set-status).
         sh_error_errno() (inside fdtable_open() itself, on the
         FDTABLE_ERROR path) already prints the actual error message;
         this only adds the missing "so don't run it, and say so"
         half. */
      int redir_failed = 0;

      if(fd_in) {
        if((fd_in->mode & FD_DUP) && fd_in->dup)
          if(fdtable_open(fd_in->dup, FDTABLE_MOVE) == FDTABLE_ERROR)
            redir_failed = 1;

        if(fdtable_open(fd_in, FDTABLE_MOVE) == FDTABLE_ERROR)
          redir_failed = 1;
      }

      if(fd_out) {
        if((fd_out->mode & FD_DUP) && fd_out->dup)
          if(fdtable_open(fd_out->dup, FDTABLE_MOVE) == FDTABLE_ERROR)
            redir_failed = 1;

        if(fdtable_open(fd_out, FDTABLE_MOVE) == FDTABLE_ERROR)
          redir_failed = 1;
      }

      if(fd_err) {
        if((fd_err->mode & FD_DUP) && fd_err->dup)
          if(fdtable_open(fd_err->dup, FDTABLE_MOVE) == FDTABLE_ERROR)
            redir_failed = 1;

        if(fdtable_open(fd_err, FDTABLE_MOVE) == FDTABLE_ERROR)
          redir_failed = 1;
      }

      exec_redir_error = redir_failed;

      TRACE(TRACE_BUILTIN,
            "run",
            trace_str("name", cmd->builtin->name),
            trace_int("argc", argc),
            trace_argv("argv", argv),
            trace_int("redir_failed", redir_failed));

      fd_write_errno = 0;
      ret = redir_failed ? 1 : cmd->builtin->fn(argc, argv);

      /* SIGINT during the builtin: the status of a child it would have killed;
         eval_interrupt_poll() consumes the flag and unwinds */
      if(interrupt_flag)
        ret = 130;

      /* output the builtin wrote went nowhere ("echo >&-", /dev/full) */
      if(ret == 0 && fd_write_errno == EPIPE) {
        ret = 128 + SIGPIPE; /* the reader went away: end quietly, as a killed writer would */
      } else if(ret == 0 && fd_write_errno) {
        errno = fd_write_errno;
        builtin_error(argv, "write error");
        ret = 1;
      }

      TRACE(TRACE_BUILTIN, "status", trace_str("name", cmd->builtin->name), trace_int("status", ret));
      break;
    }

    case H_FUNCTION: {
      struct env inst;
      struct eval e;
      struct vartab vars;

      TRACE(TRACE_EXEC, "function.call", trace_str("name", argv ? argv[0] : NULL), trace_int("argc", argc), trace_argv("argv", argv));

      vartab_push(&vars, 1);

      sh_push(&inst);
      inst.arg.v = argv;

      for(inst.arg.c = 0; argv[inst.arg.c]; inst.arg.c++)
        ;

      inst.arg.v++;
      inst.arg.c--;

      eval_push(&e, E_FUNCTION);
      sh->eval = &e;
      exec_function_enter();

      e.jump = 1;

      /* the body's return value is the function's status (not eval_pop's):
         f() { (exit 1); }; f  ->  1

         A function whose body is "(...)" rather than "{...}" must
         get the same subshell isolation (variable assignments,
         etc. not surviving the call) a bare "(...)" gets -- dispatch
         on the body's node kind the same way eval_command.c does
         for a standalone grouping, instead of always going through
         eval_cmdlist(), which runs in the current environment with
         no isolation at all.

         POSIX allows any compound command as a function body, not just
         {...} or (...). For loops, while/until loops, if statements,
         and case statements should be evaluated directly. */
      switch(cmd->fn->id) {
        /* eval_command() applies the redirections the definition carries */
        case N_SUBSHELL:
        case N_BRACEGROUP:
        case N_FOR:
        case N_WHILE:
        case N_UNTIL:
        case N_IF:
        case N_CASE: ret = eval_command(&e, cmd->fn, 0); break;
        case N_LIST: ret = eval_cmdlist(&e, &cmd->fn->nlist); break;
        default:
          /* Fallback: try eval_cmdlist for other node types */
          ret = eval_cmdlist(&e, &cmd->fn->nlist);
          break;
      }
      e.exitcode = ret;

      if(EVAL_UNWINDING() && eval_pending.target == &e) {
        ret = eval_pending.value;
        eval_pending_clear();
        e.exitcode = ret;
      }

      eval_pop(&e);

      exec_function_leave();
      sh_pop(&inst);
      vartab_pop(&vars);

      TRACE(TRACE_EXEC, "function.return", trace_str("name", argv ? argv[0] : NULL), trace_int("status", ret));
      break;
    }

    case H_PROGRAM: {
      ret = exec_program(cmd->path, argv, flag);
      break;
    }
  }

  /* POSIX requires special builtins to kill the shell on error in
     non-interactive mode -- sh_interactive (sh.h), the whole
     session's own interactive-ness, not source->mode's per-buffer
     SOURCE_IACTIVE bit, which source_push() resets for every nested
     source and would otherwise make this fire inside any `.`-sourced
     file even when the real session is interactive. */
  /* "." and "eval" hand back the status of the last command they ran,
     which is not a builtin error: ". f" with f ending in "false" or
     "return 3", and "eval false", must not kill the shell.
     "trap '' ''" (invalid signal) does not kill it either. */
  if(cmd->id == H_SBUILTIN && ret != 0 && !sh_interactive && !exec_via_command && !exec_status_passthru(cmd->builtin->fn) && !EVAL_UNWINDING()) {
    sh_raise_exit(ret);
  }

  /* if exec is set we never return! */
  if((flag & X_EXEC) && !EVAL_UNWINDING())
    sh_raise_exit(ret);

  return ret;
}
