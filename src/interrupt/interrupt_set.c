#include "../interrupt.h"

/* installs the handler, NULL restores the default
 * ----------------------------------------------------------------------- */
void
interrupt_set(interrupt_fn* fn, void* opaque) {
  interrupt_handler = fn;
  interrupt_opaque = opaque;
}
