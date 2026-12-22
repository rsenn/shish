#include "../eval.h"
#include "../trace.h"
#include "../expand.h"
#include "../tree.h"
#include "../var.h"
#include "../fdtable.h"
#include "../../lib/str.h"

/* evaluate for-loop (3.9.4.2)
 * ----------------------------------------------------------------------- */
int
eval_for(struct eval* e, struct nfor* nfor) {
  struct eval en;
  wordlist wl;
  arena_pos pos = arena_tell(&expand_arena);
  char** v;
  int i, argc, ran = 0;

  /* POSIX 3.9.4.2: "for x in ...; do" iterates over exactly the (maybe
     empty) word list following "in" -- only a bare "for x; do", with
     no "in" clause at all, falls back to the positional parameters.
     Checking "nfor->args" alone can't tell those apart: an explicit,
     empty "in" list ("for x in ; do") leaves it NULL exactly the same
     as never having an "in" clause to begin with, so it wrongly fell
     into the sh->arg.c fallback below instead of iterating zero times.
     In a context where sh->arg.c/sh->arg.v disagree about how many
     args are actually live (confirmed via a command-substitution
     subshell), that fallback also dereferenced a bogus sh->arg.v[i]
     and segfaulted instead of just leaving the loop body unrun. */
  wordlist_init(&wl, &expand_arena, var_vdefault("IFS", IFS_DEFAULT, NULL));

  if(nfor->has_in) {
    if(nfor->args)
      expand_args(nfor->args, &wl, 0);
  } else {
    for(i = 0; i < sh->arg.c; i++) {
      wordlist_cat(&wl, sh->arg.v[i], str_len(sh->arg.v[i]), X_QUOTED);
      wordlist_break(&wl);
    }
  }

  v = wordlist_argv(&wl, &argc);

  if(EVAL_UNWINDING()) {
    wordlist_free(&wl);
    arena_rewind(&expand_arena, pos);
    return 1;
  }

  /* E_EXIT from a forked pipeline stage must not reach the body: its last
     command would exec out of iteration 1 (see eval_loop.c) */
  e->flags &= ~E_EXIT;

  eval_push(&en, E_LOOP);

  en.jump = 1;

  for(i = 0; i < argc; i++) {
    if(e->flags & E_PRINT) {
      eval_print_prefix(e, fd_err->w);
      buffer_putm_internal(fd_err->w, "for ", nfor->varn, 0);

      if(nfor->args) {
        buffer_puts(fd_err->w, " in ");
        tree_printlist(nfor->args, " ", fd_err->w);
      }

      buffer_putnlflush(fd_err->w);
    }

    /* iterate the loop variable */
    var_setv(nfor->varn, v[i], str_len(v[i]), V_DEFAULT);
    TRACE(TRACE_EVAL, "for.iter", trace_str("var", nfor->varn), trace_strn("value", v[i], str_len(v[i])));

    /* evaluate loop body */
    eval_interrupt_poll();

    if(EVAL_UNWINDING())
      break;
    eval_tree(e, nfor->cmds, E_LIST);
    ran = 1;

    if(EVAL_UNWINDING() && !eval_loop_next(&en))
      break;
  }

  wordlist_free(&wl);
  arena_rewind(&expand_arena, pos);

  /* POSIX 2.9.4: a for-loop's own exit status is that of the last
     command run in its body (0 if the body never ran at all, e.g. an
     empty item list) -- "en" is a fresh eval frame pushed just for
     this loop (so break/continue can target it) and its "exitcode"
     field is never otherwise touched, since the body itself runs
     against the *caller's* "e" (needed so eval_jump() can reach an
     enclosing loop through this frame). Without copying e's value
     here, eval_pop(&en) below always returned 0 regardless of what
     the body actually did. This stayed invisible whenever another
     command in the same top-level list happened to read "$?" before
     sh_loop() next synced its own exit-status global from this
     return value -- but a for/while/until loop sitting on its own
     (the common case for real scripts) immediately clobbered "$?" to
     0 right after finishing, no matter how its body actually exited. */
  if(ran)
    en.exitcode = e->exitcode;

  /* also sync the global right away, exactly like eval_subshell() does
     for "(...)" -- otherwise a "$?" expanded by a *later* command
     still sharing this same top-level list (e.g. "for ...; done;
     echo $?" all on one line) read whatever the body's last command
     had left sh->exitcode at directly, rather than this compound
     command's own, just-computed aggregate result. */
  return sh->exitcode = eval_pop(&en);
}
