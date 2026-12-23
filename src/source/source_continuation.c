#include "../source.h"

/* a "\<newline>" was consumed: the position moves to the next line. The line
 * of the script goes on, so pending here-documents are not read here
 * ----------------------------------------------------------------------- */
void
source_continuation(void) {
  source->position.line++;
  source->position.column = 1;
  source->position.offset += 2;
}
