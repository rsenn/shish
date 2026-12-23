#include "../tree_ser.h"

#ifdef BINARY_AST
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../source.h"
#include "../trace.h"
#include "../../lib/arena.h"
#include "../../lib/buffer.h"
#include "../../lib/stralloc.h"

static void
sh_binary_run(union node* tree) {
  struct eval e;

  TRACE(TRACE_SH, "binary", trace_nodes("cmds", tree));

  /* "set -n": read, never run */
  if(sh->opts.noexec) {
    sh->exitcode = 0;
    return;
  }

  eval_push(&e, E_JCTL);
  eval_tree(&e, tree, E_ROOT | E_LIST);
  sh->exitcode = eval_pop(&e);
}

/* if the (non-interactive) source is a binary AST, run it without parsing.
 * A stream runs a command at a time, in an arena that every chunk reuses;
 * a plain blob is read whole first.
 * Returns 1 when it was one, 0 to let sh_loop() read it as script text.
 * ----------------------------------------------------------------------- */
int
sh_binary(void) {
  arena ar;
  union node* tree;
  int err = 0;

  if((source->mode & SOURCE_IACTIVE) || (fd_src->mode & FD_CHAR) || !tree_sniff(source->b))
    return 0;

  arena_init(&ar, &arena_heap, 0);

  if(tree_stream(source->b)) {
    stralloc chunk;

    stralloc_init(&chunk);

    for(;;) {
      arena_reset(&ar);

      if(!(tree = tree_chunk(&ar, source->b, &chunk, NULL, &err)))
        break;

      sh_binary_run(tree);

      if(EVAL_UNWINDING())
        break;
    }

    stralloc_free(&chunk);
  } else {
    tree = tree_load(&ar, source->b, &err);

    if(!err && tree)
      sh_binary_run(tree);
  }

  if(err) {
    buffer_puts(fd_err->w, sh_name);
    buffer_puts(fd_err->w, ": not a valid binary AST\n");
    buffer_flush(fd_err->w);
    sh->exitcode = 2;
  }

  return 1;
}
#endif
