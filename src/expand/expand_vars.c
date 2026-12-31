#include "../expand.h"
#include "../eval.h"
#include "../tree.h"

/* expand a single assignment: one "name=value" field, never split
 * never modifies the original tree (makes private copy for tilde)
 * ----------------------------------------------------------------------- */
int
expand_var(union node* var, wordlist* wl) {
  union node* owned;
  int copied = expand_tilde_assign_needed(var);

  owned = copied ? tree_copy(var) : var;

  if(copied)
    expand_tilde_assign(owned);

  expand_arg(owned, wl, X_NOSPLIT);

  /* an assignment is never pathname-expanded */
  wl->state &= ~(X_GLOB | X_GLOBRES);
  wordlist_close(wl);

  if(copied && owned)
    tree_free(owned);

  return 1;
}
