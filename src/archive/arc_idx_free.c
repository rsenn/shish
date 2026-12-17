#include "../archive.h"

#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/stralloc.h"

void
arc_idx_free(struct arc_idx* ix) {
  alloc_free(ix->slot);
  stralloc_free(&ix->names);
  byte_zero(ix, sizeof(*ix));
}
