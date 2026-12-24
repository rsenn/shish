#include "../harness.h"
#include "../trace.h"
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../history.h"
#include "../interrupt.h"
#include "../parse.h"
#include "../prompt.h"
#include "../sh.h"
#include "../source.h"
#include "../tree.h"
#include "../var.h"
#include "../job.h"
#include "builtin_config.h"

#include <unistd.h>

#define IGNOREEOF 10 /* bash's default for $IGNOREEOF */

#include "../trap.h"

/* give back the stdin read-ahead before a command runs, so the command
 * (e.g. `read`) sees the input that follows its own line:
 *
 *   lseek(0, -unread, SEEK_CUR)  then drop the buffer
 *
 * a pipe/tty (ESPIPE) keeps its buffer.
 * ----------------------------------------------------------------------- */
static void
sh_unread_stdin(void) {
  buffer* b = source->b;

  if(source->parent || b->fd != STDIN_FILENO || b->p >= b->n)
    return;

  if(lseek(STDIN_FILENO, -(off_t)(b->n - b->p), SEEK_CUR) != (off_t)-1)
    b->p = b->n = 0;
}

/* is the last command of this list a plain simple command, one that may take over the process? */
static int
sh_tail_simple(union node* n) {
  while(n->next)
    n = n->next;

  if(n->id == N_LIST)
    return n->nlist.cmds && sh_tail_simple(n->nlist.cmds);

  return n->id == N_SIMPLECMD && !n->ncmd.bgnd;
}

/* main loop, parse lines into trees and execute them
 * ----------------------------------------------------------------------- */
void
sh_loop(void) {
  struct parser p;
  union node* list;
  stralloc cmd;
  int is_interactive = !!(source->mode & SOURCE_IACTIVE);
  int ok;
  int eofs = 0; /* end-of-files in a row that "set -o ignoreeof" has swallowed */

  sh->parser = &p;

  /* if we're in interactive mode some
     additional stuff is to be initialized */
  if(is_interactive) 
    history_init();

  stralloc_init(&cmd);

  parse_init(&p, is_interactive ? P_IACTIVE : P_DEFAULT);

  while(parse_more(&p) || (is_interactive && sh->opts.ignoreeof && ++eofs < IGNOREEOF)) {
    /* "set -o ignoreeof": an interactive shell asks for "exit" instead of leaving, but gives up after
       IGNOREEOF end-of-files in a row (a closed stdin would loop forever) */
    if(p.tok & T_EOF) {
      buffer_puts(fd_err->w, "Use \"exit\" to leave the shell.");
      buffer_putnlflush(fd_err->w);
      p.pushback = 0;
      continue;
    }

    eofs = 0;
    sh_errloc_set = 0; /* parse errors report the parser's position */
    parse_lineno = source->position.line;

    var_setvint("LINENO", parse_lineno, V_DEFAULT);

    /* launch the parser to get a complete command */
    list = parse_list(&p);
    stralloc_zero(&cmd);

    /* a syntax error inside a subshell or $( ): run nothing of this line */
    if(EVAL_UNWINDING()) {
      if(list)
        tree_free(list);

      break;
    }

    /* a syntax error anywhere in the command, also inside a substitution: run nothing of it */
    ok = -1;

    if(sh_interactive) {
      ok = !p.failed && parse_end(&p);

      if(!ok && list) {
        tree_free(list);
        list = NULL;
      }
    }

    {
      char peek;

      if(sh->opts.verbose && !is_interactive && source_peek(&peek) <= 0)
        source_verbose_flush();
    }

    if(list) {
      struct eval e;

      TRACE(TRACE_SH, "loop.list", trace_int("n", tree_count(list)), trace_nodes("cmds", list));

      tree_catlist(list, &cmd, NULL);

      if(is_interactive)
        history_add(cmd.s, cmd.len);

      /* set -n: fully parse every command but never run any of them.
         POSIX requires interactive shells to ignore this option. */
      if(sh->opts.noexec && !is_interactive) {
        sh->exitcode = 0;
      } else {
        sh_unread_stdin();
        /* directly under "." (E_SOURCE): break/continue may pass on to the caller's loop */
        int under_source = eval && (eval->flags & E_SOURCE);

        char peek;
        int outermost = !eval_interrupt_frame; /* a nested sh_loop() leaves the outer frame in place */

        /* an interrupt that arrived at the prompt or after the last list is not this one's */
        interrupt_take();

        eval_push(&e, E_JCTL);
        /* the frame a Ctrl-C ends at, see eval_interrupt_poll() */
        if(outermost)
          eval_interrupt_frame = &e;

        /* the last command of a script or "-c" string execs instead of forking when nothing is left to do
           for the shell afterwards: no input, not nested (an EXIT trap is
           checked where the command runs, it may be set by this very list) */
        int tail = !is_interactive && !source->parent && !sh->parent && !under_source && !sh_subshell &&
                   source->b->fd != STDIN_FILENO && sh_tail_simple(list) &&
                   (p.tok == T_EOF || (p.tok == T_NL && source_peek(&peek) <= 0));

        eval_tree(&e, list, E_ROOT | E_LIST | (under_source ? E_EVAL : 0) | (tail ? E_EXIT : 0));

        if(EVAL_UNWINDING() && eval_pending.target == &e) {
          eval_pending_clear();
          eval_interrupting = 0;
          sh_async_exit = 0;
          e.exitcode = 130;
          buffer_putnlflush(fd_err->w);
        }

        if(outermost)
          eval_interrupt_frame = NULL;

        sh->exitcode = eval_pop(&e);
      }

      tree_free(list);
    } else if(is_interactive && interrupt_take()) {
      /* Ctrl-C at an empty prompt: "$?" is 130, as a command it ended would leave it */
      sh->exitcode = 130;
    }

    /* break/continue/return out of a "."-sourced file: stop reading it */
    if(EVAL_UNWINDING())
      break;

    if(ok < 0)
      ok = !p.failed && parse_end(&p);

    if(!ok) {
      /* sh_interactive is the session's, not this source's */
      if(!sh_interactive) {
        sh_raise_exit(1);
        break;
      }

      /* interactive: discard the input buffer */
      source_flush();
      p.pushback = 0;

      /* the error's "end of input" is not the session's */
      if(p.tok == T_EOF && p.failed)
        p.tok = T_NL;
    }

    job_update();

    /* the common, low-latency dispatch point for a real-signal trap
       whose signal fired while shish itself was busy (not blocked in
       job_wait(), which has its own matching call) doing ordinary,
       uninterruptible work between statements. */
    trap_run_pending();

    if(EVAL_UNWINDING())
      break;

#ifdef HARNESS_MODE
    /* a controller that connected meanwhile gets the harness prompt; only between top-level commands */
    if(!eval_interrupt_frame)
      harness_poll();
#endif

    /* reset prompt */
    prompt_reset();
  }

  stralloc_free(&p.sa);
  stralloc_free(&cmd);
}
