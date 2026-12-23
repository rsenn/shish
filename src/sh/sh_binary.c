#include "../tree_ser.h"

#ifdef BINARY_AST
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../source.h"
#include "../../lib/arena.h"
#include "../../lib/buffer.h"

/* if the (non-interactive) source is a binary AST, run it without parsing.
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
  tree = tree_load(&ar, source->b, &err);

  if(err) {
    buffer_puts(fd_err->w, sh_name);
    buffer_puts(fd_err->w, ": not a valid binary AST\n");
    buffer_flush(fd_err->w);
    sh->exitcode = 2;
  } else if(tree) {
    struct eval e;

    eval_push(&e, E_JCTL);
    eval_tree(&e, tree, E_ROOT | E_LIST);
    sh->exitcode = eval_pop(&e);
  }

  return 1;
}
#endif
