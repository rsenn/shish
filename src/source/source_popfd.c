#include "../source.h"
#include "../fd.h"
#include "builtin_config.h"

/* ----------------------------------------------------------------------- */
void
source_popfd(struct fd* fd) {
#if BUILTIN_ALIAS
  /* a parse that stopped inside alias text left its frames on top */
  while((source->mode & SOURCE_ALIAS) && source->fd != fd)
    source_alias_pop();

#endif
  source_pop();
  fd_pop(fd);
}
