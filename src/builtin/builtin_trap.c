#include "builtin_config.h"

#if BUILTIN_TRAP

#include "../../lib/windoze.h"
#include "../trace.h"
#include "../builtin.h"
#include "../tree.h"
#include "../parse.h"
#include "../source.h"
#include "../sh.h"
#include "../eval.h"
#include "../exec.h"
#include "../fdtable.h"
#include "../fdstack.h"
#include "../harness.h"
#include "../expand.h"
#include "../job.h"
#include "../../lib/sig.h"
#include "../../lib/scan.h"
#include "../../lib/str.h"
#include "../../lib/open.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

typedef struct trap_s {
  unsigned char sig;
  /* the trap body, or NULL for "trap '' SIG" (ignore the signal:
     SIG_IGN is installed instead of trap_relay) */
  union node* tree;
  struct trap_s* next;
  struct env* sh;
  /* body currently running / uninstalled while it ran, so whoever
     finishes running it owns the free */
  unsigned char running, orphan;
} trap;

trap* traps = 0;

enum { TRAP_IO = 252, TRAP_EXEC = 253, TRAP_DEBUG = 254, TRAP_RETURN = 255, TRAP_EXIT = 0 };

static const char*
trap_name(int sig) {
  switch((unsigned char)sig) {
    case TRAP_RETURN: return "RETURN";
    case TRAP_IO: return "IO";
    case TRAP_EXEC: return "EXEC";
    case TRAP_DEBUG: return "DEBUG";
    case TRAP_EXIT: return "EXIT";
    default: return sig_name(sig);
  }

  return 0;
}

static int
trap_byname(const char* name) {
  if(parse_isdigit(name[0])) {
    int sig;
    size_t n = scan_int(name, &sig);

    return n == str_len(name) && sig >= 0 && sig <= 64 ? sig : -1;
  }

  if(!str_case_diff(name, "RETURN"))
    return TRAP_RETURN;

  if(!str_case_diff(name, "DEBUG"))
    return TRAP_DEBUG;

  if(!str_case_diff(name, "EXEC"))
    return TRAP_EXEC;

  if(!str_case_diff(name, "IO"))
    return TRAP_IO;

  if(!str_case_diff(name, "EXIT"))
    return TRAP_EXIT;

  return sig_byname(name);
}

static trap*
trap_find(int sig) {
  trap* tr;

  for(tr = traps; tr; tr = tr->next)
    if(tr->sig == (unsigned char)sig)
      return tr;

  return 0;
}

/* does "trap '' SIG" ignore sig in this process? */
int
trap_ignores(int sig) {
  trap* tr = trap_find(sig);

  return tr && !tr->tree;
}

static void
trap_print(trap* tr) {
  buffer_puts(fd_out->w, "trap -- '");

  if(tr->tree)
    tree_print(tr->tree, fd_out->w);
  buffer_putm_internal(fd_out->w, "' ", trap_name(tr->sig), 0);
  buffer_putnlflush(fd_out->w);
}

/* set by trap_relay() (the real OS signal handler) for whichever
 * signal just fired; drained by trap_run_pending(), which does the
 * actual, unsafe-to-do-in-a-handler work. volatile sig_atomic_t is
 * the one type POSIX guarantees safe across a signal handler.
 * Indexed by raw signal number -- the pseudo-signals TRAP_EXIT (0)/
 * TRAP_DEBUG (254)/TRAP_RETURN (255) are never real OS signals, so
 * trap_relay() never touches those slots. */
static volatile sig_atomic_t trap_pending[256];
extern volatile sig_atomic_t trap_signaled; /* defined in lib/wait/waitpid_nointr.c */

/* "$?" from before the running real-signal trap body: what a bare "return" yields */
static int trap_prior_status, trap_in_signal;

/* -1 outside a real-signal trap body, else the status the body was entered with */
int
trap_return_status(void) {
  return trap_in_signal ? trap_prior_status : -1;
}

static void trap_run(int sig);

/* a trap is the script's: its functions, and its commands go through the hook */
static void
trap_handler(int sig) {
#ifdef HARNESS_MODE
  int inside = harness_swap(0);
#endif

  trap_run(sig);

#ifdef HARNESS_MODE
  harness_swap(inside);
#endif
}

static void
trap_run(int sig) {
  trap* tr;
  struct eval e;
  int was_async, was_exitcode, was_prior, was_in;

  TRACE(TRACE_SIG, "trap.handler", trace_int("sig", sig));

  if(!(tr = trap_find(sig))) {
    sh_raise_exit(1);
    return;
  }

  /* an ignored signal has SIG_IGN installed, so this is only reached
     for the synchronous EXIT/DEBUG/RETURN pseudo-traps */
  if(!tr->tree)
    return;

  /* a real-signal trap (sig > 0) fires asynchronously, interrupting
     the script possibly deep inside an in-process subshell -- an
     "exit" in its body must terminate the whole process regardless
     (see sh_async_exit in sh.h). The EXIT/DEBUG/RETURN pseudo-traps
     are always invoked synchronously instead, so "exit" inside them
     legitimately stays scoped to their natural subshell and must NOT
     set this. */
  was_async = sh_async_exit;

  if((char)sig > 0)
    sh_async_exit = 1;

  /* POSIX: the trap body sees the interrupted command's "$?", and
     "$?" is what it was again once the body has run. Only for a real
     signal -- EXIT/RETURN/DEBUG deliberately let the body's own
     status through (an "exit" in an EXIT trap never gets here). */
  was_exitcode = sh->exitcode;

  /* a bare "return" anywhere inside this body reports that same status */
  was_prior = trap_prior_status;
  was_in = trap_in_signal;

  if((char)sig > 0) {
    trap_prior_status = was_exitcode;
    trap_in_signal = 1;
  }

  /* the body can uninstall its own trap ("trap 'echo x; trap - INT'
     INT"), which would otherwise tree_free() the very tree eval_tree()
     is walking; trap_uninstall() only unlinks it while this flag is
     set and leaves the free to us. */
  tr->running = 1;

  /* the body is parsed again each time it runs so an alias defined
     since "trap" ran applies: alias X='echo 2'; trap X USR1 -> "echo 2" */
  if(alias_scan.list) {
    stralloc code;
    struct fd fd;
    struct source src;
    struct parser p;
    union node* fresh;

    stralloc_init(&code);
    tree_catlist(tr->tree, &code, NULL);
    source_buffer(&src, &fd, code.s, code.len);
    parse_init(&p, P_DEFAULT);
    fresh = parse_compound_list(&p, 0);
    source_popfd(&fd);

    eval_push(&e, 0);
    if(!EVAL_UNWINDING())
      eval_tree(&e, fresh ? fresh : tr->tree, 0);

    eval_pop(&e);

    if(fresh)
      tree_free(fresh);

    stralloc_free(&code);
  } else {
    eval_push(&e, 0);
    eval_tree(&e, tr->tree, 0);
    eval_pop(&e);
  }

  tr->running = 0;

  if(tr->orphan) {
    tree_free(tr->tree);
    alloc_free(tr);
  }

  trap_prior_status = was_prior;
  trap_in_signal = was_in;

  if((char)sig > 0)
    sh->exitcode = was_exitcode;

  /* only reached if the trap body didn't itself exit -- an exit that
     did already terminated the process by the time anything gets
     back here (see eval_subshell.c), so there's nothing stale left to
     restore in that case. */
  if(eval_pending.kind != J_EXIT)
    sh_async_exit = was_async;
}

/* the real OS-level signal handler installed by trap_install() for a
 * real signal, kept to the bare minimum of async-signal-safe work (a
 * plain memory write) instead of running the trap body here directly
 * via eval_tree(), which is allocation-heavy and not async-signal-safe.
 *
 * sig_push() installs with SA_NORESTART, so whatever syscall this
 * interrupted (typically job_wait()'s blocking wait_pid()) actually
 * returns (EINTR) instead of transparently resuming, letting
 * trap_run_pending() dispatch the trap promptly. The byte written to
 * job_sigfd[1] wakes term_read()'s select() loop, same as sh_onsig()
 * does for SIGCHLD. */
static void
trap_relay(int sig) {
  TRACE_DEFER(TRACE_SIG, "trap.relay", "sig", sig);

  trap_pending[(unsigned char)sig] = 1;
  trap_signaled = 1;

  if(job_sigfd[1] >= 0) {
    char b = 0;
    write(job_sigfd[1], &b, 1);
  }
}

/* who sent the pending signal, and was it the foreground external command
 * (a child started inside the running in-process scope): read by
 * trap_scope_defer() once the signal is dispatched from ordinary context */
static volatile pid_t trap_sender[256];
static volatile sig_atomic_t trap_sender_fg[256];

#if WINDOWS_NATIVE
/* mingw has no sigaction(): plain handler through sig_action() (a stub there) */
#define sigemptyset(s) (*(s) = 0)

static void
trap_arm(int sig) {
  struct sigaction sa;

  sa.sa_handler = trap_relay;
  sa.sa_flags = 0;
  sigemptyset(&sa.sa_mask);
  sig_action(sig, &sa, NULL);
}
#else
static void
trap_relay_info(int sig, siginfo_t* si, void* ctx) {
  pid_t from = si ? si->si_pid : 0;

  (void)ctx;
  trap_sender[(unsigned char)sig] = from;
  trap_sender_fg[(unsigned char)sig] = from > 0 && from == exec_child_pid;
  trap_relay(sig);
}

/* install trap_relay_info() for sig: sig_push()/sig_action() only carry a plain
 * handler, so the sender-aware one is set on top of them */
static void
trap_arm(int sig) {
  struct sigaction sa;

  sigfillset(&sa.sa_mask);
  sa.sa_sigaction = trap_relay_info;
  sa.sa_flags = SA_SIGINFO | (sig == SIGCHLD ? SA_NOCLDSTOP : 0);
  sigaction(sig, &sa, NULL);
}
#endif

/* runs every trap whose signal fired since the last call, from
 * ordinary (non-signal-handler) context -- see trap_relay() above.
 * Called from sh_loop(), term_read()'s select() wakeup, and
 * job_wait()'s retry loop, so a trap fires promptly even while
 * blocked on a long-running external command.
 * ----------------------------------------------------------------------- */
/* how many real-signal traps have run, and which signal the last one was:
 * "wait" returns early (128+sig) when a trap ran while it was blocked */
int trap_run_count, trap_run_sig;
static int trap_scope_defer(int sig);

/* a Ctrl-C from the web host: 0 no trap (the caller takes the default action),
 * 1 a trap will run at the next trap_run_pending(), 2 "trap '' INT" drops it
 * ----------------------------------------------------------------------- */
int
trap_interrupt(void) {
  trap* tr = trap_find(SIGINT);

  if(!tr)
    return 0;

  if(!tr->tree)
    return 2;

  trap_relay(SIGINT);
  return 1;
}

void
trap_run_pending(void) {
  int sig;

  trace_flush();

  if(!trap_signaled)
    return;

  trap_signaled = 0;

  for(sig = 1; sig < 254; sig++) {
    /* a trap did "break"/"return": the others run once that has landed */
    if(EVAL_UNWINDING()) {
      trap_signaled = 1;
      break;
    }

    if(trap_pending[sig]) {
      trap_pending[sig] = 0;
      TRACE(TRACE_SIG, "trap.pending", trace_int("sig", sig));

      if(trap_scope_defer(sig)) {
        TRACE(TRACE_SIG, "trap.deferred", trace_int("sig", sig));
        continue;
      }

      trap_run_count++;
      trap_run_sig = sig;
      trap_handler(sig);
    }
  }
}

void
trap_debug(union node* tree) {
  trap* tr;

  if((tr = trap_find(TRAP_DEBUG))) {
    struct env sh;
    stralloc stra;
    char* args[2] = {0, 0};

    stralloc_init(&stra);
    tree_cat(tree, &stra);
    args[0] = stra.s;
    sh_push(&sh);
    sh_setargs(args, 0);
    trap_handler(TRAP_DEBUG);
    sh_pop(&sh);
  }
}

/* a handler of the EXEC or IO trap: runs with "$@" = argv, its own commands are not trapped.
 * Returns 0 to go on, else the status that stands in for the command or the open.
 * ----------------------------------------------------------------------- */
static int trap_busy;

static int
trap_invoke(int sig, int argc, char** argv) {
  trap* tr;
  struct env inst;
  struct eval e;
  struct fd* fds[3];
  int n;
  int ret, optind_was = shell_optind, optofs_was = shell_optofs;

  if(trap_busy || !(tr = trap_find(sig)) || !tr->tree)
    return 0;

  trap_busy = 1;
  tr->running = 1;

  /* a redirection of the command this runs in front of may not be opened yet: the handler's
     own commands must not open it for real, so they see the descriptor underneath */
  for(n = 0; n < 3; n++) {
    fds[n] = fdtable[n];

    while(fdtable[n] && (fdtable[n]->mode & FD_OPEN) && fdtable[n]->parent)
      fdtable[n] = fdtable[n]->parent;
  }

  sh_push(&inst);
  inst.arg.v = argv;
  inst.arg.c = argc;

  eval_push(&e, E_FUNCTION);
  sh->eval = &e;
  e.jump = 1;

  ret = eval_tree(&e, tr->tree, 0);

  /* "return N" ends the handler with N; any other jump (exit) stops the command too */
  if(EVAL_UNWINDING() && eval_pending.target == &e) {
    ret = eval_pending.value;
    eval_pending_clear();
  } else if(EVAL_UNWINDING() && !ret)
    ret = 1;

  eval_pop(&e);
  sh_pop(&inst);

  for(n = 0; n < 3; n++)
    fdtable[n] = fds[n];

  tr->running = 0;

  if(tr->orphan) {
    tree_free(tr->tree);
    alloc_free(tr);
  }

  /* the handler's own builtins reset the option scan of the one this runs inside of */
  shell_optind = optind_was;
  shell_optofs = optofs_was;

  trap_busy = 0;
  return ret & 0xff;
}

/* "trap 'HANDLER' EXEC": before every simple command, argv in "$@" */
int
trap_exec(int argc, char** argv) {
  return trap_invoke(TRAP_EXEC, argc, argv);
}

/* "trap 'HANDLER' IO": before every open of a user's file the shell does itself,
 * "$@" = open PATH MODE (r, w, rw, with an a for O_APPEND); nonzero denies it (EACCES).
 * Installed as open_hook while the trap is set; the real open follows an allow.
 * ----------------------------------------------------------------------- */
static int
trap_io_open(const char* path, int flags, int mode) {
  char m[4], *argv[4];
  int acc = flags & O_ACCMODE, n = 0, deny;

  if(acc != O_WRONLY)
    m[n++] = 'r';

  if(acc != O_RDONLY)
    m[n++] = 'w';

  if(flags & O_APPEND)
    m[n++] = 'a';

  m[n] = '\0';
  argv[0] = (char*)"open";
  argv[1] = (char*)path;
  argv[2] = m;
  argv[3] = 0;

  deny = trap_invoke(TRAP_IO, 3, argv);

#ifdef HARNESS_MODE
  harness_event(path, m, deny);
#endif

  if(deny) {
    errno = EACCES;
    return -1;
  }

  return open(path, flags, mode);
}

int
trap_return(int result) {
  trap* tr;

  if((tr = trap_find(TRAP_RETURN))) {
    struct env sh;
    char* args[2] = {alloc(FMT_ULONG), 0};

    args[0][fmt_ulong(args[0], result)] = '\0';
    sh_push(&sh);
    sh_setargs(args, 0);
    trap_handler(TRAP_RETURN);
    sh_pop(&sh);
  }

  return result;
}

/* is the EXIT trap body running right now? */
int
trap_exit_running(void) {
  trap* tr = trap_find(TRAP_EXIT);

  return tr && tr->running;
}

/* process that last set the EXIT trap: a forked child runs it at its end only if it set it itself */
static pid_t trap_exit_pid;

int
trap_exit_set_here(void) {
  return trap_exit_pid == sh_pid && trap_find(TRAP_EXIT) != NULL;
}

/* status pending when the EXIT trap began: a bare "exit" in it uses this */
static int trap_exit_status;

int
trap_exit_pending(void) {
  return trap_exit_status;
}

int
trap_exit(int exitcode) {
  trap* tr;

  /* an "exit" inside the EXIT trap ends the shell, it does not run the trap again */
  if((tr = trap_find(TRAP_EXIT)) && !tr->running) {
    struct env sh;

    trap_exit_status = exitcode;
    sh_push(&sh);           /* shares the positional parameters of the shell that exits */
    sh.exitcode = exitcode; /* a bare "exit" in the trap keeps the status */
    trap_handler(TRAP_EXIT);
    sh_pop(&sh);
  }

  return exitcode;
}

/* remove any existing trap for exactly this signal/pseudo-signal --
 * used both by "trap - SIG" and, before installing a new one, by
 * trap_install() itself. Every real-signal trap has a matching
 * sig_push(); popping it here keeps a re-trapped signal from leaking
 * the old tree/list node and from exhausting sig_push()'s small
 * fixed-size per-signal stack (SIGSTACKSIZE, 16).
 * ----------------------------------------------------------------------- */
static void
trap_set_relay(trap* t, void (*handler)(int)) {
  struct sigaction sa;

  if(handler == trap_relay) {
    trap_arm(t->sig);
    return;
  }

  sa.sa_handler = handler;
  sa.sa_flags = 0;
  sigemptyset(&sa.sa_mask);
  sig_action(t->sig, &sa, NULL);
}

/* an interactive shell may reset a signal that was ignored on entry:
 * "trap - INT" then means the default action, which is what children
 * inherit
 * ----------------------------------------------------------------------- */
static void
trap_reset_entry_ignore(int sig) {
  struct sigaction sa;
  int shell_sig = sig == SIGINT || sig == SIGQUIT || sig == SIGTERM;

  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;

  if((char)sig > 0 && shell_sig && (sh_async || (sh_interactive && sh_subshell))) {
    /* "trap - SIG" in a subshell: default action, not the shell's own ignore */
    sa.sa_handler = SIG_DFL;
    sig_action(sig, &sa, NULL);

    if(sig_was_ignored(sig))
      sig_unignore(sig);
  } else if((char)sig > 0 && sig_was_ignored(sig) && sh_interactive) {
    sa.sa_handler = shell_sig ? SIG_IGN : SIG_DFL;
    sig_action(sig, &sa, NULL);
    sig_unignore(sig);
  }
}

static int
trap_uninstall(int sig) {
  trap **ptr, *t;

  /* POSIX 2.11: a signal already ignored on entry to a non-interactive
     shell cannot be trapped or reset -- "trap - SIG" is a silent
     no-op for it there, same as trap_install() below. An interactive
     shell has no such restriction. "non-interactive" here means the
     whole session (sh_interactive, sh.h, decided once at startup),
     not source->mode's per-buffer SOURCE_IACTIVE -- a `.`-sourced
     file must not regain this restriction just because it's a nested
     source in an otherwise-interactive shell. */
  if((char)sig > 0 && sig_was_ignored(sig) && !sh_interactive)
    return 0;

  for(ptr = &traps; (t = *ptr); ptr = &(*ptr)->next) {
    if(t->sig == (unsigned char)sig) {
      if((char)t->sig > 0) {
        sig_pop(sig);
        trap_reset_entry_ignore(sig);

        /* discard any not-yet-dispatched occurrence of this signal:
           trap_relay() may have already set trap_pending[sig] without
           trap_run_pending() having drained it yet. Left set, the
           next trap_run_pending() call would dispatch it against
           whatever trap is now installed -- if none, trap_handler()
           falls back to sh_exit(1), killing the process for what
           looks like a completely untrapped signal. */
        trap_pending[(unsigned char)sig] = 0;
      }

      *ptr = t->next;

      /* while a subshell is evaluating, the parent shell's
         trap_snapshot_save() may still reference this node (see
         eval_subshell.c) -- leak it for now (orphaned but safe, same
         tradeoff eval_function.c already makes for redefined
         functions via the same exec_subshell_depth counter);
         trap_snapshot_restore() frees anything left over once the
         subshell that's actually responsible for it exits. */
      if(t->running)
        /* trap_handler() is inside this very tree right now; it frees
           the node once the body returns */
        t->orphan = 1;
      else if(!exec_subshell_depth) {
        if(t->tree)
          tree_free(t->tree);

        alloc_free(t);
      }

      return 0;
    }
  }

  if((unsigned char)sig == TRAP_IO)
    open_hook = 0;

  trap_reset_entry_ignore(sig);

  TRACE(TRACE_SIG, "trap.uninstall", trace_int("sig", sig));

  return 1;
}

static void
trap_install(int sig, union node* tree) {
  struct eval* e;
  trap* tr;

  /* POSIX 2.11: a signal already ignored on entry to a non-interactive
     shell stays ignored -- the trap is accepted syntactically but
     never actually installed, and the signal's real disposition
     (still whatever it was at startup) is left untouched, so a
     forked/exec'd child inherits the same ignore for free. An
     interactive shell may still trap or reset it. See
     trap_uninstall()'s matching check for why this is sh_interactive
     rather than source->mode's SOURCE_IACTIVE. */
  if((char)sig > 0 && sig_was_ignored(sig) && !sh_interactive) {
    if(tree)
      tree_free(tree);
    return;
  }

  /* replace, don't stack, any trap already installed for this exact
     signal -- see trap_uninstall()'s comment */
  trap_uninstall(sig);

  if(sig == TRAP_EXIT)
    trap_exit_pid = sh_pid;

  tr = alloc(sizeof(trap));

  assert(tr);

  tr->sig = sig;
  tr->tree = tree;
  tr->running = 0;
  tr->orphan = 0;
  tr->next = traps;
  tr->sh = sh;
  traps = tr;

  TRACE(
      TRACE_SIG, "trap.install", trace_int("sig", sig), trace_str("name", trap_name(sig)), trace_int("ignore", !tree));

  if((char)sig > 0) {

    /* sig_push() saves the signal's current disposition on a
       per-signal stack, installing trap_relay (not trap_handler
       itself) with SA_MASKALL (no re-entry) and SA_NORESTART (an
       interrupted syscall actually returns). trap_uninstall()'s
       matching sig_pop() restores exactly what was there before.
       A NULL tree is "trap '' SIG": the kernel ignores the signal
       outright, which is also what a child process must inherit. */
    sig_push(sig, tree ? &trap_relay : SIG_IGN);

    if(tree)
      trap_arm(sig);
    TRACE(TRACE_SIG, "push", trace_int("sig", sig), trace_str("handler", tree ? "trap_relay" : "SIG_IGN"));

  } else if((unsigned char)sig == TRAP_EXEC) {
    /* nothing to arm: trap_exec() looks the entry up before each command */
  } else if((unsigned char)sig == TRAP_IO) {
    open_hook = tree ? trap_io_open : 0;
  } else if((unsigned char)sig == TRAP_DEBUG) {
    e = eval_find(E_ROOT);

    assert(e);

    e->debug = trap_debug;

  } else if(sig == TRAP_EXIT || (unsigned char)sig == TRAP_RETURN) {

    if((e = eval_find(sig ? E_FUNCTION : E_ROOT)))
      e->destructor = sig ? trap_return : trap_exit;

  } else {
    assert(0);
  }
}

/* snapshot/restore the global trap list around a subshell (see
 * eval_subshell.c), the same way exec_functions_save/restore isolates
 * function definitions -- eval_subshell() doesn't fork, so without
 * this a "trap CMD SIG" run inside "( ... )" would stay installed and
 * fire later in the parent. The saved array is NULL-terminated rather
 * than paired with a count, since a live trap node pointer is never
 * itself NULL.
 * ----------------------------------------------------------------------- */
/* the outermost subshell's saved list = the traps of the shell that "$$" names,
 * and what a signal sent to "$$" from inside "( )" / "$( )" is judged against */
static trap** trap_outer;
static int trap_snap_depth;
static volatile sig_atomic_t trap_deferred[256];

/* a signal for the shell that "$$" names arrives while an in-process subshell
 * runs: its trap waits for the outermost subshell to finish (bash's subshell is
 * a separate process, so the parent's trap runs after it)
 * ----------------------------------------------------------------------- */
static int
trap_scope_defer(int sig) {
#if WINDOWS_NATIVE
  (void)sig;
  return 0;
#else
  trap *t = trap_find(sig), **p;

  if(!trap_snap_depth || !t)
    return 0;

  for(p = trap_outer; p && *p; p++)
    if(*p == t) {
      struct job* j = trap_sender_fg[sig] ? NULL : (trap_sender[sig] > 0 ? job_bypid(trap_sender[sig]) : NULL);

      /* sent by a command this subshell started ("kill -s SIG $PPID"): meant for
         the subshell, whose trap is reset, so the default action applies */
      if(trap_sender_fg[sig] || (j && j->level > 0)) {
        struct sigaction dfl;

        TRACE(TRACE_SIG, "trap.scope.default", trace_int("sig", sig));

        if(sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU)
          return 1;

        sigemptyset(&dfl.sa_mask);
        dfl.sa_handler = SIG_DFL;
        dfl.sa_flags = 0;
        sigaction(sig, &dfl, NULL);
        kill(getpid(), sig);
        trap_arm(sig);
        return 1;
      }

      trap_deferred[sig] = 1;
      return 1;
    }

  return 0;
#endif
}

/* "kill -s SIG $$" from inside an in-process subshell: the signal is for the
 * enclosing shell, whose disposition -- not the subshell's reset one -- applies.
 *
 *   trap set          -> run once the outermost subshell is done
 *   trap '' set       -> ignored (returns 1, nothing to do)
 *   no trap (default) -> returns 0, the caller really sends it
 * ----------------------------------------------------------------------- */
int
trap_signal_parent(int sig) {
  trap** p;

  if(!trap_snap_depth || sig <= 0 || sig >= 254)
    return 0;

  for(p = trap_outer; p && *p; p++) {
    if((*p)->sig != sig)
      continue;

    if((*p)->tree)
      trap_deferred[sig] = 1;

    return 1;
  }

  /* a stopped parent is continued by the still-running subshell ("kill -s
   * CONT $$"); in-process there is only one process, and stopping it would
   * hang forever, so the stop is dropped and the CONT is then harmless */
  return sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU;
}

void*
trap_snapshot_save(void) {
  trap* p;
  trap** nodes;
  size_t n = 0, i;

  for(p = traps; p; p = p->next)
    n++;

  TRACE(TRACE_SIG, "trap.snapshot", trace_int("count", n));

  nodes = NULL;

  if(n) {
    nodes = alloc((n + 1) * sizeof(trap*));

    for(p = traps, i = 0; p; p = p->next, i++)
      nodes[i] = p;

    nodes[n] = NULL;
  }

  if(trap_snap_depth++ == 0)
    trap_outer = nodes;

  return nodes;
}

void
trap_snapshot_restore(void* handle) {
  trap** nodes = handle;
  trap* t = traps;
  size_t n = 0, k;

  if(nodes)
    while(nodes[n])
      n++;

  TRACE(TRACE_SIG, "trap.restore", trace_int("count", n));

  /* undo anything installed fresh during the subshell: a node not in
     the saved array didn't exist when the subshell started, so free
     it and sig_pop() to revert its OS-level handler. A node that does
     appear survived trap_uninstall()'s exec_subshell_depth guard;
     relinking the saved array below restores the parent's exact list
     regardless of any surgery done to it meanwhile. */
  while(t) {
    trap* next = t->next;
    int keep = 0;

    for(k = 0; k < n; k++) {
      if(nodes[k] == t) {
        keep = 1;
        break;
      }
    }

    if(!keep) {
      if((char)t->sig > 0) {
        sig_pop(t->sig);

        /* same as trap_uninstall(): don't leave a not-yet-dispatched
           occurrence to fire later against whatever's now installed. */
        trap_pending[(unsigned char)t->sig] = 0;
      }

      if(t->running)
        t->orphan = 1;
      else {
        if(t->tree)
          tree_free(t->tree);

        alloc_free(t);
      }
    }

    t = next;
  }

  for(k = 0; k < n; k++)
    if((char)nodes[k]->sig > 0 && nodes[k]->tree)
      trap_set_relay(nodes[k], trap_relay);

  for(k = 0; k + 1 < n; k++)
    nodes[k]->next = nodes[k + 1];

  if(n) {
    nodes[n - 1]->next = NULL;
    traps = nodes[0];
  } else {
    traps = NULL;
  }

  if(nodes)
    alloc_free(nodes);

  /* back in the shell "$$" names: hand over what the subshell signalled it */
  if(--trap_snap_depth == 0) {
    trap_outer = NULL;

    for(k = 1; k < 254; k++) {
      if(trap_deferred[k]) {
        trap_deferred[k] = 0;
        trap_pending[k] = 1;
        trap_signaled = 1;
      }
    }
  }
}

/* caught traps are reset to the default action in a subshell or forked
 * child ("trap '' SIG" ignores stay); the list itself is left alone so
 * "trap" can still print it, and trap_snapshot_restore() re-arms them.
 * ----------------------------------------------------------------------- */
void
trap_reset_caught(void) {
  trap* t;

  /* in-process scope: the process is the enclosing shell's too, so its
     handler stays and trap_scope_defer() holds the signal back */
  if(!sh_child)
    return;

  for(t = traps; t; t = t->next)
    if((char)t->sig > 0 && t->tree && !(sh_async && (t->sig == SIGINT || t->sig == SIGQUIT)))
      trap_set_relay(t, SIG_DFL);
}

/* output stuff
 * ----------------------------------------------------------------------- */
const char help_trap[] = "    Run a command when the shell receives a signal.\n"
                         "\n"
                         "    -l              list signal names and numbers\n"
                         "    -p              print traps currently set for signal_spec (or all)\n"
                         "    arg             command to run when signal_spec is received;\n"
                         "                    '-' restores the signal's default action\n"
                         "    signal_spec     signal name/number, or EXIT/DEBUG/RETURN/EXEC/IO\n"
                         "                    EXEC runs before each command with its argv in \"$@\";\n"
                         "                    a nonzero status skips the command and becomes its status\n";

int
builtin_trap(int argc, char* argv[]) {
  union node* cmds = 0;
  const char* code;
  int c, ret = 0, list = 0, print = 0, ignore = 0, signum;

  /* check options, -l for list, -p for output */
  while((c = shell_getopt(argc, argv, "lp")) > 0) {
    switch(c) {
      case 'l': list = 1; break;
      case 'p': print = 1; break;
      default: return builtin_invopt(argv);
    }
  }

  if(argc < 2)
    print = 1;

  if(list) {
    const char* name;
    unsigned char num, count = 0;

    for(num = TRAP_IO; (name = trap_name(num)); num++, count++) {
      if(count && (count % 5) == 0)
        buffer_putc(fd_out->w, '\n');

      buffer_putulong0(fd_out->w, num, 3);
      buffer_puts(fd_out->w, ") ");
      buffer_putspad(fd_out->w, name, 6);
    }

    buffer_putnlflush(fd_out->w);
    return 0;
  }

  if(print) {
    trap* tr;

    if(shell_optind == argc) {
      const char* name;
      unsigned char num;

      for(num = TRAP_IO; (name = trap_name(num)); num++) {
        if((tr = trap_find(num)))
          trap_print(tr);
      }

      return 0;
    }

    for(; shell_optind < argc; shell_optind++) {
      if((signum = trap_byname(argv[shell_optind])) == -1) {
        builtin_errmsg(argv, argv[shell_optind], "no such signal");
        return 1;
      }

      if((tr = trap_find(signum)))
        trap_print(tr);
    }

    return 0;
  }

  /* "trap 2 QUIT": a first operand that is an unsigned integer is a condition,
     and every operand is reset to its default */
  if(argv[shell_optind] && parse_isdigit(argv[shell_optind][0]) &&
     scan_uint(argv[shell_optind], &(unsigned int){0}) == str_len(argv[shell_optind])) {
    code = "-";
  } else {
    if(argc - shell_optind < 2) {
      builtin_errmsg(argv, "usage", "trap [-lp] [[arg] signal_spec ...]");
      return 2;
    }

    code = argv[shell_optind++];
  }

  /* POSIX has three dispositions, not two:
       "trap - SIG"     reset to the default action
       "trap '' SIG"    ignore the signal
       "trap CODE SIG"  run CODE
     Only a genuinely empty operand means ignore. */
  ignore = (code[0] == '\0');

  if(!ignore && str_diff(code, "-")) {
    struct fd fd;
    struct source src;
    struct parser p;

    /* create a new i/o context and initialize a parser */
    source_buffer(&src, &fd, code, str_len(code));
    parse_init(&p, P_DEFAULT);

    /* parse the string as a compound list */
    cmds = parse_compound_list(&p, 0);

    source_popfd(&fd);
  }

  for(; argv[shell_optind]; shell_optind++) {
    if((signum = trap_byname(argv[shell_optind])) == -1) {
      builtin_errmsg(argv, argv[shell_optind], "no such signal");

      if(cmds)
        tree_free(cmds);

      return 1;
    }

    TRACE(TRACE_BUILTIN, "trap", trace_int("sig", signum), trace_str("code", code));

    /* "trap CODE SIG1 SIG2 ..." parses CODE only once (cmds, above)
       but installs it against every listed signal -- each needs its
       own independent tree, not a shared pointer, since
       trap_install()/trap_uninstall() tree_free()s the tree a
       replaced/removed signal owned. */
    if(cmds)
      trap_install(signum, tree_copy(cmds));
    else if(ignore)
      trap_install(signum, NULL);
    else
      /* removing a trap that isn't there is a no-op, not an error:
         "trap" is a special builtin, so a nonzero return here would
         exit a non-interactive shell. */
      trap_uninstall(signum);
  }

  if(cmds)
    tree_free(cmds);

  return ret;
}
#endif /* BUILTIN_TRAP */
