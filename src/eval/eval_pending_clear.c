#include "../eval.h"
#include "../parse.h"

void
eval_pending_clear(void) {
  eval_pending.kind = J_NONE;
  eval_pending.value = 0;
  eval_pending.target = 0;
  parse_aborted = 0;
}
