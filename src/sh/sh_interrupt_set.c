#include "../interrupt.h"

/* installs the handler, NULL restores the default
 * ----------------------------------------------------------------------- */
void
sh_interrupt_set(sh_interrupt_fn* fn, void* opaque) {
  sh_interrupt_handler = fn;
  sh_interrupt_opaque = opaque;
}
