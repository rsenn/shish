#include "../../lib/windoze.h"
#include "../../lib/str.h"
#include "../../lib/byte.h"
#include "../../lib/alloc.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "../fdtable.h"
#include "../trace.h"
#include "../sh.h"
#include "../builtin.h"
#include "../eval.h"
#include "builtin_config.h"
#include "../exec.h"
#include "../trap.h"
#include "../expand.h"
#include "../fdstack.h"
#include "../harness.h"
#include "../job.h"
#include "../parse.h"
#include "../redir.h"
#include "../source.h"
#include "../tree.h"
#include "../vartab.h"
#include "../job.h"

#if !WINDOWS_NATIVE
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <errno.h>
#include <string.h>

#if BUILTIN_TRAP
/* the command a "trap ... EXEC" sees: "command [-p] [--] ls" and "builtin ls" are
 * the command ls; NULL when the line only inspects ("command -v ls") */
static char**
eval_exec_trap_argv(char** argv, int* argc) {
  while(*argc > 1 && (str_equal(argv[0], "command") || str_equal(argv[0], "builtin"))) {
    int n = 1;

    while(n < *argc && (str_equal(argv[n], "-p") || str_equal(argv[n], "--")))
      n++;

    if(n >= *argc || argv[n][0] == '-')
      return NULL;

    argv += n;
    *argc -= n;
  }

  return argv;
}
#endif

/* evaluate a simple command (3.9.1)
 *
 * this function doesn't put stuff in background, it always wait()s, so
 * it only needs to fork() real programs
 * ----------------------------------------------------------------------- */
int
eval_simple_command(struct eval* e, struct ncmd* ncmd) {
  int argc, status = 0, assign_error = 0, redir_error = 0, via_command = 0;
  int tail = 0; /* this command takes the process over (execve without fork) */
  char** argv;
  union node *r, *redir = ncmd->rdir;
  wordlist wl, wla; /* command words, assignments; both live in expand_arena until end: */
  arena_pos apos = arena_tell(&expand_arena);
  struct command cmd = {H_BUILTIN, {0}};
  struct vartab vars;
  struct fdstack io;
  char buf[FD_BUFSIZE];

  wordlist_init(&wl, &expand_arena, var_vdefault("IFS", IFS_DEFAULT, NULL));
  byte_zero(&wla, sizeof(wla));

  /* expand arguments,
     if there are arguments we start a hashed search for the command */
  expand_error = 0;

  TRACE(TRACE_EVAL,
        "simple_command",
        trace_loc("loc", &e->pos),
        trace_int("nassign", tree_count(ncmd->vars)),
        trace_int("nredir", tree_count(ncmd->rdir)),
        trace_int("bgnd", ncmd->bgnd));

  /* reset before the words are expanded, so a "$(...)" in the command
     word ("$(exit 11)" with no command name left) counts for the
     "no command" status below; sh->exitcode itself is untouched */
  sh->cmdsubst_ran = 0;

  expand_args(ncmd->args, &wl, 0);
  argv = wordlist_argv(&wl, &argc);

  if(argc) {
    cmd = exec_hash(argv[0], 0);

#if BUILTIN_HASH
    exec_map_apply(&cmd, argv, 0);
#endif

    /* "command [-p] [--] exec ..." runs as "exec ...", so its
       redirections persist. */
#if BUILTIN_COMMAND
    if(cmd.id == H_BUILTIN && cmd.builtin && cmd.builtin->fn == &builtin_command) {
      int n = 1;

      while(n < argc && (str_equal(argv[n], "-p") || str_equal(argv[n], "--")))
        n++;

      if(n < argc && str_equal(argv[n], "exec") && (cmd = exec_hash("exec", H_FUNCTION)).id == H_EXEC) {
        argv += n;
        argc -= n;
        via_command = 1;
      }
    }
#endif
  }

  /* E_EXIT: the last command of a forked stage, or of the shell's own input. The shell keeps running for
     a builtin (its redirections and traps are undone afterwards) and for an EXIT trap, which an earlier
     command of the same list may have set */
  tail = (e->flags & E_EXIT) && (sh_child || (cmd.id == H_PROGRAM && !trap_exit_set_here()));

#ifdef HARNESS_MODE
  /* the harness's hook may know a name the search does not */
  if(argc && !cmd.ptr && harness_hooked()) {
    cmd.id = H_PROGRAM;
    cmd.path = argv[0];
  }
#endif

  /* POSIX 2.8.1: an expansion error means this command does not run at
     all, and its status is nonzero. A non-interactive shell never gets
     here -- expand_param() has already exited it. */
  if(EVAL_UNWINDING()) {
    redir = NULL; /* none applied yet, nothing to undo */
    goto end;
  }

  if(expand_error) {
    expand_error = 0;
    status = 1;
    goto end;
  }

#if BUILTIN_TRAP
  /* "trap ... EXEC": before the redirections and assignments, so the
     handler runs in the caller's environment; nonzero skips the command */
  if(argc) {
    int targc = argc;
    char** targv = eval_exec_trap_argv(argv, &targc);

    if(targv && (status = trap_exec(targc, targv))) {
      redir = NULL; /* none applied yet, nothing to undo */
      goto end;
    }
  }
#endif

  /* redirections of a command without a name run in a subshell
     environment: "< ${x=y}" must not leave x set. Assignments in the
     same command are applied to the current environment, so no scope
     then. */
  if(!argc && ncmd->rdir && !ncmd->vars && varstack != &vars)
    vartab_push(&vars, 0);

  /* do redirections if present */
  if((ncmd->rdir || (ncmd->bgnd && !job_monitor())) && cmd.id != H_EXEC)
    fdstack_push(&io);

  /* POSIX 2.9.3.1 (Asynchronous Lists): "the standard input for an
     asynchronous list, before any explicit redirections are
     performed, shall be considered to be assigned to a file that has
     the same properties as /dev/null" -- except when job control is
     enabled, when this redirection does not occur. Pushed first,
     exactly like a real "< /dev/null" would be (fd_push()+fd_open(),
     the same two calls redir_eval()/redir_open() make for a plain
     "<file"), so this command's own real redirections -- the loop
     right below, if it has any -- naturally override it by pushing
     their own fd 0 entry on top, the same last-one-wins semantics any
     two of the command's own redirections targeting the same fd
     already have. Doing this here, before that loop, rather than
     after forking for the background (as a raw dup2() on fd 0 would
     have to), is what makes it correctly precede a redirection that
     is itself relative to "the current fd 0" (e.g. "cmd <&0 &") --
     that dup must see this null default already in place, not
     whatever fd 0 happened to mean before this command ran. */
  if(ncmd->bgnd && !job_monitor() && cmd.id != H_SBUILTIN && cmd.id != H_EXEC) {
    struct fd* nullfd = fd_push_alloc(STDIN_FILENO, FD_READ);

    fd_open(nullfd, "/dev/null", 0);

    if(fd_needbuf(nullfd))
      fd_setbuf(nullfd, buf, FD_BUFSIZE);
  }

  for(r = ncmd->rdir; r; r = r->next) {
    struct fd* fd = NULL;

    /* if its the exec special builtin the new fd needs to be persistent */
    if(cmd.id != H_EXEC)
      fd = fd_alloc();

    /* return if a redirection failed. Force immediate resolution
       (R_NOW) rather than the usual lazy one when there's no command
       to run at all ("args == NULL" -- e.g. a bare "<_no_such_file_"):
       exec_command.c is what forces (and checks) lazy resolution for
       an actual command's fd 0/1/2 right before running it, but that
       code never runs here, so nothing would ever open()/notice the
       failure at all otherwise (redirect-failure-does-not-block-
       execution-or-set-status -- this is the "no command" half of it;
       exec_command.c's own fdtable_open() result checks are the
       other). */
    if(redir_eval(&r->nredir, fd, (cmd.id == H_EXEC || argc == 0 || ncmd->vars ? R_NOW : 0))) {
      redir_error = 1;
      status = 1;
      goto end;
    }

    /* check if we need to initialize fd buffers for the new redirection */
    if(fd_needbuf(r->nredir.fd)) {
      /* if its not exec then set up buffers for
         temporary redirections on the stack */
      if(cmd.id != H_EXEC)
        fd_setbuf(r->nredir.fd, buf, FD_BUFSIZE);
      else
        fd_allocbuf(r->nredir.fd, FD_BUFSIZE);
    }
  }

  /* POSIX 2.9.1: the redirections are performed before the assignments are expanded
     ("a=$(cat f) 3>f cmd" sees the file the redirection just made) */
  /* expand and set the variables,
     mark them for export if we're gonna execute a command --
     cmdsubst_ran (reset above) tells the "no command, only
     assignments" status handling below whether a command substitution
     ran in the words or the assignments, as opposed to "sh->exitcode
     is just still holding the previous command's status" */

  if(ncmd->vars) {
    char** assigns;
    int nassign, k;

    wordlist_init(&wla, &expand_arena, NULL);
    expand_vars(ncmd->vars, &wla);
    assigns = wordlist_argv(&wla, &nassign);

    if(EVAL_UNWINDING())
      goto end;

    /* if we don't exit after the command, have a command and not a
       special builtin the variable changes should be temporary --
       pushed as a function-like scope (the "1") so that a *non-local*
       var_create() elsewhere (a builtin like "read" writing its
       target variable, or a called function doing a plain, non-
       "local" assignment) walks straight past it to the real
       enclosing scope instead of being silently captured and thrown
       away by vartab_pop() below along with the prefix assignment
       itself. Confirmed both ways were broken before: "IFS=x read
       line" leaked IFS afterward (no scope was pushed for "read" at
       all, since it used to be misclassified as H_SBUILTIN), and once
       that got fixed, "FOO=bar f" for a function f that sets a plain
       (non-local) global went from "leaks FOO, keeps its own global
       write" to "keeps neither" -- var_create()'s walk-past-transient-
       scope logic (already used to skip a *function call's* own
       scope for exactly this reason) didn't know this prefix-
       assignment scope was transient too, since it was pushed with
       function=0. */
    int temp_scope = !tail && cmd.ptr && cmd.id != H_SBUILTIN && cmd.id != H_EXEC;

    if(temp_scope) {
      TRACE(TRACE_EVAL, "prefix_scope.enter");
      vartab_push(&vars, 1);
    }

    for(k = 0; k < nassign; k++) {
      /* the field is NUL-terminated in the arena: a stralloc view, capacity len + 1 */
      stralloc sa = {assigns[k], str_len(assigns[k]), str_len(assigns[k]) + 1};

      if(e->flags & E_PRINT) {
        size_t offs = byte_chr(sa.s, sa.len, '=');

        if(offs < sa.len)
          offs++;

        eval_print_prefix(e, fd_err->w);
        buffer_put(fd_err->w, sa.s, offs);
        eval_print_word(&sa.s[offs], sa.len - offs, fd_err->w);
        buffer_putnlflush(fd_err->w);
      }

      /* when a temp scope was pushed above, V_LOCAL forces the
         assignment into that exact scope, bypassing the same
         walk-past-transient-scope logic used elsewhere -- the prefix
         assignment itself must land here, not wherever an existing
         same-named variable already lives, or it would permanently
         overwrite that variable instead of shadowing it for just this
         command's duration. Without a temp scope (a special builtin,
         or E_EXIT), there's nothing to shadow into -- fall back to
         ordinary assignment semantics, which already correctly finds
         and updates whatever scope the variable actually lives in. */
      TRACE(TRACE_EVAL, "assign", trace_strn("var", sa.s, sa.len), trace_int("export", cmd.ptr != 0), trace_int("temp", temp_scope));

      if(!var_setsa(&sa, (cmd.ptr ? V_EXPORT : V_DEFAULT) | (temp_scope ? V_LOCAL : 0))) {
        status = 1;
        assign_error = 1;
        break;
      }
    }

    if(status)
      goto end;
  }

  /* if there is no command we can return after
     setting the vars and doing the redirections -- per POSIX, this
     command's status is that of the last command substitution
     performed in one of the assignments above, or 0 if none ran */
  if(argc == 0) {
    status = sh->cmdsubst_ran ? sh->exitcode : 0;
    goto end;
  }

  /* when the command wasn't found we abort. exec_lasterrno is what
     exec_hash()/exec_path() actually saw (ENOENT if nothing on PATH
     matched, EACCES/EISDIR if something did but couldn't run) --
     plain "errno" isn't trustworthy here, since redirections, variable
     expansion and everything else between the lookup and this check
     routinely clobber it */
  if(cmd.ptr == NULL) {
    /* the redirections above only *allocate* a pending fd (FD_OPEN,
       real open()/dup2() deferred) -- exec_command() is what normally
       resolves them, right before running a builtin or program. We
       bail out before ever reaching exec_command(), so without this,
       the message below goes out through whatever fd_err->w was still
       wired to beforehand (typically the original terminal), and the
       redirection target file is never even created */
    if(fd_in)
      fdtable_open(fd_in, FDTABLE_MOVE);

    if(fd_out)
      fdtable_open(fd_out, FDTABLE_MOVE);

    if(fd_err)
      fdtable_open(fd_err, FDTABLE_MOVE);

    source_msg(&e->pos);

    buffer_puts(fd_err->w, argv[0]);
    buffer_putm_internal(fd_err->w, ": ", strerror(exec_lasterrno), 0);
    buffer_putnlflush(fd_err->w);
    errno = exec_lasterrno;
    status = exec_error();
    goto end;
  }

  TRACE(TRACE_EXPAND, "args", trace_argv("argv", argv));

  if(e->flags & E_PRINT) {
    eval_print_prefix(e, fd_err->w);

    if(eval_print_argv(argv, fd_err->w))
      buffer_putnlflush(fd_err->w);
  }

  /* execute the command, this may or may not return, depending on E_EXIT */
  exec_redir_error = 0;
  status = exec_command(&cmd, argc, argv, (tail ? X_EXEC : 0) | (ncmd->bgnd ? X_NOWAIT : 0));

  redir_error |= exec_redir_error;

  if(ncmd->bgnd) {
    struct job* j = job_current();

    /* no job when the background start failed (fork error) */
    if(j && !j->command)
      j->command = tree_string((union node*)ncmd);
  }

end:

  /* restore variable stack */
  if(varstack == &vars) {
    TRACE(TRACE_EVAL, "prefix_scope.leave");
    vartab_pop(&vars);
  }

  wordlist_free(&wla);
  wordlist_free(&wl);
  arena_rewind(&expand_arena, apos);

  /* undo redirections */

  if(fdstack == &io) {
    fdstack_pop(&io);
  } else if(cmd.id != H_EXEC) {
    for(r = redir; r; r = r->next)
      fd_pop(r->nredir.fd);
  }

  sh->exitcode = status;
  TRACE(TRACE_EVAL, "simple_command.status", trace_int("status", status));

  /* POSIX 2.8.1: a non-interactive shell exits on either of these.
       assignment error    any command, or none:  "readonly a=a; a=b"
       redirection error   special builtins only: "shift <_no_such_file_"
     The same redirection error on a plain utility is not fatal.
     sh_interactive (the whole session's own interactive-ness, sh.h)
     is what gates this, not source->mode's SOURCE_IACTIVE bit -- the
     latter is reset for every nested source (a `.`-sourced file), so
     checking it here would kill an interactive shell the moment one
     of these fails one level into any sourced file. */
  if((assign_error || (redir_error && !via_command && (cmd.id == H_SBUILTIN || cmd.id == H_EXEC))) && !sh_interactive && !EVAL_UNWINDING()) {
    sh_raise_exit(status);
  }

  return status;
}
