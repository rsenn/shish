#include "../../lib/byte.h"
#include "../job.h"
#include "../../lib/str.h"
#include "../../lib/alloc.h"
#include "../../lib/wait.h"
#include "../../lib/windoze.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "../builtin.h"
#include "../eval.h"
#include "../exec.h"
#include "../trace.h"
#include "../expand.h"
#include "../fdstack.h"
#include "../harness.h"
#include "../fdtable.h"
#include "../parse.h"
#include "../../lib/stralloc.h"
#include "../vartab.h"

#include "builtin_config.h"

#if WINDOWS_NATIVE
#include "../../lib/unix.h"
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#if BUILTIN_TRAP
#include "../trap.h"
#endif

/* filter-chain scanner: finds a trailing run of adjacent pure-builtin stages
 * that hand off through an in-process buffer (struct filter_ops) instead of
 * fork()+pipe(). Every check is conservative: a false negative only falls
 * back to the always-correct fork()+pipe() path.
 * ----------------------------------------------------------------------- */

extern union node* functions; /* exec_search.c; see term_complete.c etc. for the same extern */

/* is arg one literal chunk that needs no expansion? *s / *n: its raw bytes.
 * A quoted chunk still has parse_squoted()'s protection:  '\n'  ->  \\n
 * ----------------------------------------------------------------------- */
static int
pipeline_word_literal(union node* arg, const char** s, size_t* n) {
  union node* w;

  if(!arg || arg->id != N_ARG || expand_tilde_needed(arg) || expand_brace_needed(arg))
    return 0;

  w = arg->narg.list;

  if(!w || w->next || w->id != N_ARGSTR)
    return 0;

  switch(w->nargstr.flag) {
    case S_UNQUOTED:
    case S_SQUOTED:
    case S_DQUOTED: break;
    default: return 0;
  }

  if(w->nargstr.flag == S_UNQUOTED && byte_chr(w->nargstr.s, w->nargstr.len, '\\') < w->nargstr.len)
    return 0;

  *s = w->nargstr.s;
  *n = w->nargstr.len;
  return 1;
}

/* resolves a literal command name to a filter-capable builtin, using
 * exec_search()'s own precedence for the one case that matters here:
 * a same-named function shadows the builtin at real exec time, so a
 * shadowed name must not chain (it wouldn't be this builtin that
 * actually runs). External commands can't be
 * filter-capable, so unlike exec_search() this never needs a PATH lookup. */
static struct builtin_cmd*
pipeline_filter_builtin(const char* name) {
  struct builtin_cmd* b = builtin_search((char*)name, B_DEFAULT);
  struct nfunc* fn;

  if(!b)
    b = builtin_search((char*)name, B_SPECIAL); /* "set" */

#ifdef HARNESS_MODE
  /* every stage goes through the hook */
  if(harness_hooked())
    return NULL;
#endif

  /* "set -x" traces a stage as it is evaluated, which a chained one never is */
  if(!b || !b->filter || !b->filter->ops || sh->opts.xtrace)
    return NULL;

  for(fn = functions ? &functions->nfunc : NULL; fn; fn = fn->next)
    if(!str_diff(name, fn->name))
      return NULL;

  return b;
}

/* can these words be expanded without running a command? "$(cat)" needs a
 * real fd 0 and 1; only literals and plain "$var" are known to need none.
 * ----------------------------------------------------------------------- */
static int
pipeline_words_run_nothing(union node* node) {
  for(; node; node = node->next) {
    if(node->id == N_ARG || node->id == N_ASSIGN) {
      if(!pipeline_words_run_nothing(node->narg.list))
        return 0;
    } else if(node->id == N_REDIR) {
      if(!pipeline_words_run_nothing(node->nredir.word))
        return 0;
    } else if(node->id != N_ARGSTR && !(node->id == N_ARGPARAM && !node->nargparam.word)) {
      return 0;
    }
  }

  return 1;
}

/* the last stage reads a chain through the shell's own fd_in, which only a
 * builtin can see; an external command would inherit the real fd 0 and read
 * nothing. A function or compound command may run one, so it gets the pump
 * too, as does a "$( )" in its words: only a simple command naming (as a
 * literal) a builtin reads in-process.
 * ----------------------------------------------------------------------- */
static int
pipeline_last_reads_in_process(union node* node) {
  const char* s;
  size_t n;
  char name[64];

  while(node->next)
    node = node->next;

  if(node->id != N_SIMPLECMD || !pipeline_words_run_nothing(node->ncmd.args) ||
     !pipeline_words_run_nothing(node->ncmd.vars) || !pipeline_words_run_nothing(node->ncmd.rdir))
    return 0;

  if(!node->ncmd.args)
    return 1;

  if(!pipeline_word_literal(node->ncmd.args, &s, &n) || n >= sizeof(name))
    return 0;

  byte_copy(name, n, s);
  name[n] = 0;

#ifdef HARNESS_MODE
  /* the hook is a function, which may run a program */
  if(harness_hooked())
    return 0;
#endif

  /* these builtins start a program, which reads the real fd 0: it gets the pump */
  {
    static const char* const runs[] = {"timeout", "env", "xargs", "command", "exec", "nice", "nohup", NULL};
    int i;

    for(i = 0; runs[i]; i++)
      if(!str_diff(name, runs[i]))
        return 0;
  }

  return builtin_search(name, B_DEFAULT) || builtin_search(name, B_SPECIAL) || builtin_search(name, B_EXEC);
}

/* feeds the chain's last link to an external last command: a detached
 * child (double fork, so nothing is left to reap) drains it into a fresh
 * pipe whose read end this returns, -1 on failure. either way the parent is
 * done with the last ctx afterwards; the child owns its copy until it exits.
 *
 *   const struct filter_ops** ops   the n opened stages, first to last
 *   void**                    ctx   their contexts
 *   int*                      stfd  pipefail only: read end of a pipe the child fills
 *                                   with one status byte per stage before it closes
 *                                   the data pipe (NULL: not wanted)
 * ----------------------------------------------------------------------- */
static int
pipeline_chain_pump(const struct filter_ops** ops, void** ctx, int n, int* stfd) {
  int p[2], sp[2] = {-1, -1}, ws;
  pid_t pid;
  buffer b;

  if(pipe(p) == -1) {
    filter_close(ops[n - 1], ctx[n - 1]);
    return -1;
  }

  if(stfd && pipe(sp) == -1)
    sp[0] = sp[1] = -1;

  buffer_filter_init(&b, ops[n - 1], ctx[n - 1]);

  if((pid = fork()) == -1) {
    close(p[0]);
    close(p[1]);

    if(sp[0] != -1) {
      close(sp[0]);
      close(sp[1]);
    }

    b.deinit(&b);
    return -1;
  }

  if(pid == 0) {
    ssize_t r;
    int i;

    if(fork() != 0)
      _exit(0);

    close(p[0]);

    if(sp[0] != -1)
      close(sp[0]);

    while((r = buffer_feed(&b)) > 0) {
      const char* x = buffer_PEEK(&b);
      ssize_t w;

      while(r > 0 && (w = write(p[1], x, (size_t)r)) > 0) {
        x += w;
        r -= w;
      }

      if(r > 0)
        break; /* the reader is gone */

      b.p = b.n;
    }

    /* statuses first: the data pipe only closes at exit, and that EOF is what
       lets the last command (and so the parent) finish */
    for(i = 0; sp[1] != -1 && i < n; i++) {
      unsigned char st = (unsigned char)filter_status(ops[i], ctx[i]);

      if(write(sp[1], &st, 1) != 1)
        break;
    }

    _exit(0);
  }

  close(p[1]);

  if(sp[1] != -1)
    close(sp[1]);

  if(stfd)
    *stfd = sp[0];

  wait_pid(pid, &ws);
  b.deinit(&b);
  return p[0];
}

/* does the last member leave the shell it runs in ("a | exit 3")? Such a member needs a
 * subshell of its own, so the unforked last-member path must not take it. */
static int
pipeline_last_leaves_shell(struct npipe* npipe) {
  static const char* const names[] = {"exec", 0};
  union node* last = npipe->cmds;
  const char* s;
  size_t n;
  int i;

  while(last && last->next)
    last = last->next;

  if(!last || last->id != N_SIMPLECMD || !last->ncmd.args || !pipeline_word_literal(last->ncmd.args, &s, &n))
    return 0;

  for(i = 0; names[i]; i++)
    if(str_len(names[i]) == n && !byte_diff(names[i], n, s))
      return 1;

  return 0;
}

/* pipeline_filter_prepare: node chains iff it's a plain simple command
 * (no local assignments, no redirections of its own -- both would
 * need real fd/scope machinery this path skips) whose entire word
 * list is bare literals (pipeline_word_literal(), above) naming a
 * filter-capable builtin. On success returns that builtin and fills
 * *argv_out / *argc_out with freshly copied, NUL-terminated argv
 * strings the caller owns (pipeline_filter_argv_free()'s job).
 * ----------------------------------------------------------------------- */
static struct builtin_cmd*
pipeline_filter_prepare(union node* node, char*** argv_out, int* argc_out) {
  union node* a;
  int argc = 0, i;
  char** argv;
  const char* s0;
  size_t n0;
  char name[64];
  struct builtin_cmd* b;

  if(!node || node->id != N_SIMPLECMD || node->ncmd.vars || node->ncmd.rdir || !node->ncmd.args)
    return NULL;

  for(a = node->ncmd.args; a; a = a->next) {
    const char* s;
    size_t n;

    if(!pipeline_word_literal(a, &s, &n))
      return NULL;

    argc++;
  }

  pipeline_word_literal(node->ncmd.args, &s0, &n0); /* argv[0]; already validated above */

  if(n0 >= sizeof(name))
    return NULL;

  byte_copy(name, n0, s0);
  name[n0] = 0;

  if(!(b = pipeline_filter_builtin(name)))
    return NULL;

  argv = alloc((size_t)(argc + 1) * sizeof(char*));

  if(!argv)
    return NULL;

  for(a = node->ncmd.args, i = 0; a; a = a->next, i++) {
    const char* s;
    size_t n;
    stralloc sa;

    pipeline_word_literal(a, &s, &n);
    argv[i] = alloc(n + 1);

    if(!argv[i]) {
      while(i > 0)
        alloc_free(argv[--i]);

      alloc_free(argv);
      return NULL;
    }

    byte_copy(argv[i], n, s);
    argv[i][n] = 0; /* expand_unescape() looks one byte ahead */

    /* shrinks in place, so argv[i] stays big enough */
    sa.s = argv[i];
    sa.len = n;
    sa.a = n + 1;
    expand_unescape(&sa, parse_isesc);
  }

  argv[argc] = NULL;
  *argv_out = argv;
  *argc_out = argc;
  return b;
}

static void
pipeline_filter_argv_free(char** argv) {
  int i;

  if(!argv)
    return;

  for(i = 0; argv[i]; i++)
    alloc_free(argv[i]);

  alloc_free(argv);
}

/* pipeline_filter_prepare() over every non-last stage: the static half of
 * chaining N builtin filters into the last stage. All ncmd-1 stages qualify
 * or none do; one that does not sends the whole pipeline to job_fork()/fd_pipe().
 *
 * Returns ncmd-1 and fills *b_out, *argv_out, *argc_out (arrays the caller
 * owns, parallel to npipe->cmds); returns 0 with everything freed on failure. */
static int
pipeline_filter_prepare_chain(struct npipe* npipe, struct builtin_cmd*** b_out, char**** argv_out, int** argc_out) {
  int n = (int)npipe->ncmd - 1;
  struct builtin_cmd** b;
  char*** argv;
  int* argc;
  union node* node;
  int i;

  if(n <= 0)
    return 0;

  b = alloc((size_t)n * sizeof(*b));
  argv = alloc((size_t)n * sizeof(*argv));
  argc = alloc((size_t)n * sizeof(*argc));

  if(!b || !argv || !argc) {
    alloc_free(b);
    alloc_free(argv);
    alloc_free(argc);
    return 0;
  }

  for(node = npipe->cmds, i = 0; node->next; node = node->next, i++) {
    if(!(b[i] = pipeline_filter_prepare(node, &argv[i], &argc[i]))) {
      while(i > 0) {
        i--;
        pipeline_filter_argv_free(argv[i]);
      }

      alloc_free(b);
      alloc_free(argv);
      alloc_free(argc);
      return 0;
    }
  }

  *b_out = b;
  *argv_out = argv;
  *argc_out = argc;
  return n;
}

#if !defined(HAVE_FORK)
/* evaluate a pipeline without fork() (2.9.2): each stage runs to completion
 * in-process, as its own subshell environment (eval_subshell.c), before the
 * next starts. No concurrency, no streaming.
 *
 *   stage stdout  -> in-memory buffer via fd_subst(), as "$(...)" does
 *   stage stdin   <- that buffer via fd_here(), as here-documents do
 *
 * The last stage runs in the caller's environment ("lastpipe", as zsh/ksh).
 * Persistent redirections leak across stages, as in eval_subshell.c.
 * ----------------------------------------------------------------------- */
static int
eval_pipeline_sequential(struct eval* e, struct npipe* npipe) {
  union node* node;
  char* prev_s = NULL;
  size_t prev_len = 0;
  int have_prev = 0;
  int last_ret = 0;

  if(npipe->bgnd) {
    /* nothing to background a pipeline *onto* when nothing can
       fork() -- running it synchronously anyway would silently hide
       that "&" did nothing, so this errors loudly instead. Loud over
       silent, matching the entire reason this path exists (see
       eval-pipeline-silent-on-fork-failure in BUGS). */
    sh->exitcode = sh_error("background pipelines are not supported without a working fork()");
    return sh->exitcode;
  }

  for(node = npipe->cmds; node; node = node->next) {
    int is_last = (node->next == NULL);
    stralloc captured;
    struct fdstack io;
    struct fd_state fdst;
    struct fd out_fd, in_fd;
    int ret;

    stralloc_init(&captured);

    fdstack_push(&io);
    fd_state_save(&fdst);

    if(!is_last)
      fd_subst(fd_push(&out_fd, STDOUT_FILENO, FD_WRITE), &captured);

    if(have_prev) {
      stralloc from_prev;

      from_prev.s = prev_s;
      from_prev.len = prev_len;
      fd_here(fd_push(&in_fd, STDIN_FILENO, FD_READ), &from_prev);
    }

    if(is_last) {
      /* zsh/ksh run a pipeline's *last* command in the current shell
         instead of isolating it too, so e.g. "cmd | read x" sets $x
         here instead of in a throwaway subshell -- matches the
         lastpipe branch in eval_pipeline() below, and needs none of
         that branch's job-control caveat: this path never forks
         anything at all, so there is no process group for this stage
         to be left out of. eval_tree() already updates sh->exitcode
         as a side effect; any exit/jump this stage triggers correctly
         unwinds through the caller's own setjmp frame instead of a
         local one, exactly as it would for a plain top-level command. */
      eval_tree(e, node, 0);
      ret = sh->exitcode;
    } else {
      struct vartab vars;
      struct env she;
      struct func_snapshot funcs;
#if BUILTIN_TRAP
      void* traps_snap;
#endif
      struct eval en;
      int exited = 0;

      vartab_push(&vars, 0);
      sh_push(&she);
      exec_functions_save(&funcs);
#if BUILTIN_TRAP
      traps_snap = trap_snapshot_save();
#endif

      eval_push(&en, E_ROOT);

      en.jump = 1;
      /* neither E_LIST nor E_EXIT: node->next here is the *next
         pipeline stage*, not more of this one, so this must evaluate
         node alone -- E_LIST would make eval_tree() walk straight
         into the next stage as if it were part of this one's own
         list. E_EXIT means "safe to execve() this disposable
         process" (see eval_cmdlist.c); there is no disposable
         process here, only the one real, ongoing shell. */
      eval_tree(&en, node, 0);

      if(EVAL_UNWINDING() && eval_pending.target == &en) {
        exited = eval_pending.kind == J_EXIT;
        en.exitcode = eval_pending.value;
        eval_pending_clear();
      } else if(en.destructor) {
        en.exitcode = en.destructor(en.exitcode);

        if(EVAL_UNWINDING()) {
          en.exitcode = eval_pending.value;
          eval_pending_clear();
        }
      }

      ret = eval_pop(&en);

#if BUILTIN_TRAP
      trap_snapshot_restore(traps_snap);
#endif
      exec_functions_restore(&funcs);
      sh_pop(&she);
      vartab_pop(&vars);

      /* a real-signal-triggered "exit" (sh_async_exit) needs to keep
         propagating past this stage, same as eval_subshell.c's
         identical block -- this call never returns when it fires */
      if(exited && sh_async_exit)
        sh_raise_exit(ret);
    }

    if(have_prev)
      fd_pop(&in_fd); /* frees prev_s, via fd_here()'s deinit */

    if(!is_last)
      fd_pop(&out_fd); /* does not free captured.s -- fd_subst() sets
                           no deinit; ownership passes to the next
                           stage's fd_here() call below instead */

    fdstack_pop(&io);
    fd_state_restore(&fdst);

    last_ret = ret;

    if(!is_last) {
      prev_s = captured.s;
      prev_len = captured.len;
      have_prev = 1;
    }
  }

  sh->exitcode = last_ret;
  return sh->exitcode;
}
#endif /* !defined(HAVE_FORK) */

/* evaluate a pipeline (3.9.2)
 * ----------------------------------------------------------------------- */
int
eval_pipeline(struct eval* e, struct npipe* npipe) {
#if !defined(HAVE_FORK)
  return eval_pipeline_sequential(e, npipe);
#else
  union node* node;
  struct fdstack st;
  struct fd* pipes = 0;
  unsigned int n;
  int pid = 0, prevfd = -1, status = -1;
  struct job* job;

  /* filter chaining:
       chain_b/argv/argc    chain_n static candidates
       chain_ctx/ops        the chain_committed (<= chain_n) stages that opened
       chain_link           chain_committed-1 buffers, one per hand-off;
                            the last stage reads the final opened stage directly */
  struct builtin_cmd** chain_b = NULL;
  char*** chain_argv = NULL;
  int* chain_argc = NULL;
  int chain_n = 0;
  void** chain_ctx = NULL;
  const struct filter_ops** chain_ops = NULL;
  buffer* chain_link = NULL;
  int chain_committed = 0;
  int pf;
  int chain_pumped = 0, pump_fd = -1, pump_stfd = -1;
  int* chain_st = NULL; /* pipefail: each opened stage's status, read while it is still open */
  int stage;

  /* zsh/ksh run a foreground pipeline's *last* command in the current
     shell instead of forking it too, so e.g. "cmd | read x" sets $x
     here instead of in a throwaway subshell -- bash needs "shopt -s
     lastpipe" to opt in; this matches zsh/ksh's unconditional default
     instead. Restricted to job-control-inactive pipelines (matching
     bash's own restriction on lastpipe) because job_fork() puts a
     pipeline's forked members in their own process group and hands
     them the terminal when monitor mode is on (see job_fork.c) --
     running the last member unforked here would leave it outside
     that group while it's still the terminal's foreground group. */
  int lastpipe = !npipe->bgnd && !job_monitor() && !pipeline_last_leaves_shell(npipe);

  /* filter chaining over the whole non-last prefix, into the last stage
     (already unforked by lastpipe, so overwriting its stdin is safe).
     All candidates open() or none do; only stage 0 reads a real fd.

     A candidate can still decline at open() (`grep -c`, a bad pattern);
     open() has no side effects before it commits, so the stages before it
     are rolled back (.close()) and the pipeline runs as if never chained. */
  /* one stage feeding a pumped last stage would cost a fork more than a pipe does */
  if(lastpipe && (npipe->ncmd > 2 || pipeline_last_reads_in_process(npipe->cmds)))
    chain_n = pipeline_filter_prepare_chain(npipe, &chain_b, &chain_argv, &chain_argc);

  TRACE(TRACE_EVAL,
        "pipeline",
        trace_int("stages", npipe->ncmd),
        trace_int("bgnd", npipe->bgnd),
        trace_int("lastpipe", lastpipe),
        trace_int("filter_chain", chain_n));

  if(chain_n > 0) {
    buffer* upstream = fd_in->r;

    chain_ctx = alloc((size_t)chain_n * sizeof(*chain_ctx));
    chain_ops = alloc((size_t)chain_n * sizeof(*chain_ops));
    chain_st = alloc((size_t)chain_n * sizeof(*chain_st));

    if(chain_n > 1)
      chain_link = alloc((size_t)(chain_n - 1) * sizeof(*chain_link));

    for(stage = 0; stage < chain_n; stage++) {
      /* exec_command.c resets these the same way before calling any
         builtin's fn() -- open() runs shell_getopt() over chain_argv
         too, and a stale cursor left over from an earlier stage (or an
         earlier command entirely) indexes past this stage's own small
         argv array instead of parsing it. */
      shell_optind = 1;
      shell_optofs = 0;
      chain_ops[stage] = chain_b[stage]->filter->ops;
      chain_ctx[stage] = filter_open(chain_ops[stage], chain_argc[stage], chain_argv[stage], upstream);

      if(!chain_ctx[stage]) {
        int j;

        /* all-or-nothing (see the comment above this loop): every
           earlier stage in this attempt gets rolled back too, not
           just left "committed" -- job_new() below sizes its proc
           table from chain_committed, and a stage that's actually
           going to job_fork() below needs a slot in it. */
        for(j = 0; j < stage; j++)
          chain_link[j].deinit(&chain_link[j]);

        chain_committed = 0;
        break;
      }

      chain_committed++;

      if(stage < chain_n - 1) {
        buffer_filter_init(&chain_link[stage], chain_ops[stage], chain_ctx[stage]);
        upstream = &chain_link[stage];
      }
    }
  }

  /* an external last command cannot see the chain's in-process buffer:
     pump the last link into a real pipe for it instead */
  if(chain_committed > 0 && !pipeline_last_reads_in_process(npipe->cmds)) {
    chain_pumped = 1;
    pump_fd = pipeline_chain_pump(chain_ops, chain_ctx, chain_committed, sh->opts.pipefail ? &pump_stfd : NULL);
  }

  if((job = job_new(npipe->ncmd - (lastpipe ? 1 : 0) - chain_committed))) {
    job->bgnd = npipe->bgnd;
    job->pipefail = sh->opts.pipefail;
  } else {
    buffer_puts(fd_err->w, "no job control");
    buffer_putnlflush(fd_err->w);
  }

  fdstack_push(&st);

  for(node = npipe->cmds, stage = 0; node; node = node->next, stage++) {
    struct fd *in = 0, *out = 0;
    char inbuf[FD_BUFSIZE];
    int is_last = (node->next == NULL);
    /* this stage is one of the chain_committed opened before the loop
       -- it never forks, never gets a real pipe, and (below) never
       does anything at all in this loop: it already ran, on demand,
       as whatever later stage pulled it through chain_link[]/the true
       last stage's fd_filter() wiring. */
    int chained = stage < chain_committed;

    /* if there was a previous command we read input from pipe -- or,
       if this is the true last (lastpipe) stage right after a fully
       committed chain, from that chain instead (prevfd is untouched
       at -1 for the whole chain: none of its stages ever got a real
       pipe), in which case "in" still has to exist so the "is_last &&
       lastpipe" branch below has something to fd_close()+fd_filter(). */
    if(is_last && pump_fd >= 0)
      prevfd = pump_fd;

    if(prevfd >= 0 || (is_last && lastpipe && chain_committed > 0)) {

      in = fd_push_alloc(STDIN_FILENO, FD_READ | (prevfd >= 0 ? FD_PIPE : 0));

      if(prevfd >= 0) {
        fd_setfd(in, prevfd);

        /* fd_init() (via fd_push()) leaves ->r with a NULL, zero-length
           buffer -- fine for a *forked external* program (it never
           reads through this struct at all, just inherits the raw pipe
           fd via dup2()), but a builtin runs in-process and reads
           through fd_in->r directly. read(fd, NULL, 0) is well-defined
           to return 0 immediately, which buffer_get_until() (and
           everything built on it) can't tell apart from real EOF --
           "cmd | builtin_that_reads_stdin" silently produced no output
           at all, for every such builtin, confirmed with "echo hi | cat"
           (redir-pipeline-builtin-stdin-unbuffered, fixes/90). */
        if(fd_needbuf(in))
          fd_setbuf(in, inbuf, sizeof(inbuf));
      }
    }

    /* if it isn't the last command we have to create a pipe to pass
       output to the next command -- unless this stage is chained: it
       never runs for real, so it never has an "out" to feed anything
       through a real pipe either. */
    if(node->next && !chained /* || (fd_out->mode & FD_SUBST) == FD_SUBST */) {

      out = fd_push_alloc(STDOUT_FILENO, FD_WRITE | FD_PIPE);

      if((prevfd = fd_pipe(out)) == -1) {
        /* prevfd is already -1 here; close(-1) is a no-op that only
           risks clobbering errno (with EBADF) before it's reported */
        sh_error_errno("pipe creation failed");
      }
    }

    /* fdstack_npipes()/fdstack_pipe() wire a real pipe for a
       command-substitution target found in the fdstack (fd_subst()
       only sets up an in-process stralloc sink, nothing a forked
       child can write into -- and job_fork() always forks, even for
       a builtin). This only makes sense for the *last* pipeline
       member: it's the only one whose stdout the substitution target
       actually cares about, and calling it for an earlier member
       would hijack that member's stdout away from the inter-stage
       pipe ("out" above) that's supposed to feed the next member's
       stdin instead. exec_program.c uses this same pair for the
       (pipeline-free) command-substitution case. Skipped when
       "is_last && lastpipe": that member never forks below, so its
       stdout already reaches the substitution's fd_subst() sink
       directly, the same way any other in-process command's would --
       no real pipe needs to bridge a fork that isn't happening. */
    if(!node->next && !(is_last && lastpipe) && (n = fdstack_npipes(FD_HERE | FD_SUBST))) {
      pipes = alloc(FDSTACK_ALLOC_SIZE(n));
      fdstack_pipe(n, pipes);
    }

    if(is_last && lastpipe) {
      if(chain_committed > 0 && !chain_pumped) {
        /* the whole chain ahead of this stage already opened, before
           the loop: repurpose this (already fd_push()'d) stdin to
           read from its last link instead of a real pipe -- fd_close()
           first, or fd_filter()'s own buffer_init() would silently
           orphan the fd_push() above (nothing else still points at it
           to close later). */
        fd_close(in);
        fd_filter(in, chain_ops[chain_committed - 1], chain_ctx[chain_committed - 1]);
      }

      /* run directly in the current shell instead of forking -- see
         the "lastpipe" comment above. eval_simple_command() already
         updates sh->exitcode as a side effect, so nothing further is
         needed to make "$?" reflect this stage; E_EXIT is also wrong
         here for the same reason it's wrong in
         eval_pipeline_sequential() -- there is no disposable forked
         process to execve() into, only the one real, ongoing shell. */
      {
        struct eval en;
        int exited = 0;
#if BUILTIN_TRAP
        void* traps_snap = trap_snapshot_save(); /* the stage's traps end with it */
#endif

        eval_push(&en, E_ROOT);
        en.jump = 1;
        eval_tree(&en, node, 0);
#if BUILTIN_TRAP
        /* a signal that arrived in the last command, before the traps go */
        if(!EVAL_UNWINDING())
          trap_run_pending();
#endif

        /* "return"/"exit" end this stage only, the EXIT trap has run then */
        if(EVAL_UNWINDING() && eval_pending.target == &en) {
          exited = eval_pending.kind == J_EXIT;
          sh->exitcode = eval_pending.value;
          eval_pending_clear();
        } else if(en.destructor) {
          sh->exitcode = en.destructor(sh->exitcode);

          if(EVAL_UNWINDING()) {
            sh->exitcode = eval_pending.value;
            eval_pending_clear();
          }
        }

        eval_pop(&en);
#if BUILTIN_TRAP
        trap_snapshot_restore(traps_snap);
#endif

        if(exited && sh_async_exit)
          sh_raise_exit(sh->exitcode);
      }

      /* a pumped chain ran in a detached child: it sends its statuses back
         through pump_stfd (missing ones, e.g. the last command quit early, stay 0) */
      for(pf = 0; pf < chain_committed; pf++) {
        unsigned char st;

        chain_st[pf] = 0;

        if(!sh->opts.pipefail)
          continue;

        if(!chain_pumped)
          chain_st[pf] = filter_status(chain_ops[pf], chain_ctx[pf]);
        else if(pump_stfd != -1 && read(pump_stfd, &st, 1) == 1)
          chain_st[pf] = st;
      }

      if(pump_stfd != -1)
        close(pump_stfd);
    } else if(chained) {
      /* already opened in the pre-pass before this loop, and reads on
         demand through chain_link[]/the true last stage's fd_filter()
         wiring above -- nothing left to do for it here. job_new()
         was already sized without this stage, so job_wait() below
         doesn't wait on a proc slot job_fork() never filled. */
    } else if(!(pid = job_fork(job, node, npipe->bgnd))) {
      /* the read end of this stage's own output pipe is the next stage's:
         a writer that holds it open never gets SIGPIPE ("yes | head -1") */
      if(out && prevfd >= 0) {
        fdtable_untrack(prevfd);
        close(prevfd);
      }

      /* exit after evaluating this subtree; "return"/"exit" carry their status */
      {
        int ret = eval_tree(e, node, E_EXIT);

        if(EVAL_UNWINDING() && (eval_pending.kind == J_RETURN || eval_pending.kind == J_EXIT))
          ret = eval_pending.value;

        exit(sh_child_exit(ret));
      }
    } else {
      TRACE(TRACE_EVAL, "pipeline.fork", trace_int("pid", pid));
    }

    if(!node->next && pipes) {
      unsigned int i;

      /* the pipe write-end(s) fdstack_pipe() created above are only
         needed by the child we just forked into -- close our own
         (parent-side) copies before draining, or fdstack_data()'s
         read() would never see EOF (our own open copy would keep the
         pipe writable forever). Matches exec_program.c's
         fdstack_pop(&io) (which is fdstack_pop(&st) below, but that
         has to wait until every pipeline member has run) followed by
         fdstack_data() -- the same shared drain used there, so a
         command substitution nested inside this pipeline's own
         members gets read back correctly too, not just this one. */
      for(i = 0; i < n; i++)
        fd_pop(&pipes[i]);

      fdstack_data();
    }

    if(out)
      fd_pop(out);

    if(in)
      fd_pop(in);
  }

  fdstack_pop(&st);

  if(!npipe->bgnd) {
    job_wait(job, 0, &status);
  } else {
    /* backgrounding a pipeline ("cmd1 | cmd2 &") succeeds as soon as
       it's launched -- status is never touched by job_wait() (it's
       not called for a bgnd pipeline), so leaving it at its initial
       -1 would report a bogus 255 as "$?" once that's wired up below */
    status = 0;
  }

  if(pipes)
    alloc_free(pipes);

  /* pipefail: job_wait() already picked the rightmost non-zero forked member.
     with lastpipe the true last member (sh->exitcode) is checked first, then
     the forked ones, then the chained ones -- members from right to left */
  if(sh->opts.pipefail && lastpipe && !npipe->bgnd) {
    int worst = sh->exitcode;

    if(!worst && job && job->nproc)
      worst = WAIT_STATUS(status);

    for(pf = chain_committed; !worst && pf-- > 0;)
      worst = chain_st[pf];

    sh->exitcode = worst;
  }

  if(job)
    job_free(job);

  if(chain_b) {
    int j;

    /* chain_link[0..chain_committed-2]: the last committed stage's ctx
       already closed above, via fd_pop(in)'s fd_filter_deinit() --
       every earlier one only ever got wrapped in one of these, so this
       is the one place left that closes it (buffer_filter_init() wired
       filter_close(ops, ctx) into (b)->deinit itself). Nothing to do here for
       a declined chain (chain_committed == 0): the pre-pass already
       rolled every opened stage back to this same state before the
       loop ever ran. */
    for(j = 0; j < chain_committed - 1; j++)
      chain_link[j].deinit(&chain_link[j]);

    alloc_free(chain_link);
    alloc_free(chain_ctx);
    alloc_free(chain_ops);
    alloc_free(chain_st);

    for(j = 0; j < chain_n; j++)
      pipeline_filter_argv_free(chain_argv[j]);

    alloc_free(chain_argv);
    alloc_free(chain_argc);
    alloc_free(chain_b);
  }

  /* eval_simple_command() updates sh->exitcode directly (not just its
     return value) so "$?" sees a command's status immediately, even
     from a later command on the very same line -- e->exitcode only
     gets synced back to sh->exitcode once the *whole* line's
     eval_tree() call returns (see eval_pop()/sh_loop.c), which is too
     late for "cmd1 | cmd2; echo $?" sitting on one line together.
     Without this, "$?" after a pipeline kept reporting whatever it
     was *before* the pipeline ran. Skipped for "lastpipe": "status"
     there is job_wait()'s view of the *other*, forked members --
     the true last member already set sh->exitcode itself, directly,
     by running unforked above; POSIX's pipeline exit status is that
     last member's, not any earlier one's. */
  if(!lastpipe)
    sh->exitcode = WAIT_STATUS(status);

  return sh->exitcode;
#endif /* !defined(HAVE_FORK) */
}
