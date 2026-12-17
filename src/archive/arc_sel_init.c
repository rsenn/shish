#include "../archive.h"

#include <lib/byte.h>

void arc_sel_init(struct arc_sel* sel)
{
  byte_zero(sel, sizeof(*sel));
}
