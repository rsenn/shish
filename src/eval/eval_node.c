#include "../fd.h"
#include "../trace.h"
#include "../eval.h"
#include "../sh.h"
#include "../tree.h"
#include <assert.h>

/* evaluate a tree node(-list maybe)
 * ----------------------------------------------------------------------- */
int
eval_node(struct eval* e, union node* node) {
  int ret = -1;

#ifdef _DEBUG
  assert(!EVAL_UNWINDING());
#endif

  if(e->debug)
    e->debug(node);

  if(EVAL_UNWINDING())
    return 0;

  tree_location(node, &e->pos);

  TRACE(TRACE_EVAL,
        "node",
        trace_kind("kind", node->id),
        trace_loc("loc", &e->pos),
        trace_flags("flags", e->flags, trace_eval_flags, 11));

  switch(node->id) {
    case N_SIMPLECMD: {
      struct location saved = sh_errloc;
      int was_set = sh_errloc_set;

      sh_errloc = e->pos;
      sh_errloc_set = 1;
      ret = eval_simple_command(e, &node->ncmd);
      sh_errloc = saved;
      sh_errloc_set = was_set;
      break;
    }

    case N_FUNCTION: {
      ret = eval_function(e, &node->nfunc);
      break;
    }

    case N_LIST: {
      ret = eval_cmdlist(e, &node->nlist);
      break;
    }

    /* brace groups must route through eval_command so the group's
       redirections (parse_grouping stores them in ngrp.rdir) are
       applied before the body runs */
    case N_BRACEGROUP:
    case N_IF:
    case N_FOR:
    case N_CASE:
    case N_WHILE:
    case N_UNTIL:
    case N_SUBSHELL: {
      ret = eval_command(e, node, 0);
      break;
    }

    case N_PIPELINE: {
      ret = eval_pipeline(e, &node->npipe);
      break;
    }

    case N_TIME: {
      ret = eval_time(e, &node->ntime);
      break;
    }

    case N_AND:
    case N_OR:
    case N_NOT: {
      ret = eval_and_or(e, &node->nandor);
      break;
    }

    default: {
      ret = 0;
      break;
    }
  }

  return ret;
}
