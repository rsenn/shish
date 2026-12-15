#ifndef ARCHIVE_H
#define ARCHIVE_H

/* the code tar, cpio, zip, unzip and pax share, on top of libarchive.
 * design: doc/tar-plan.md. Everything is prefixed arc_ (libarchive's own
 * names start with archive_) and compiled only with HAVE_LIBARCHIVE. */

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "filter.h"
#include <stddef.h>

struct archive;

/* one archive stream: the libarchive handle and how its bytes move.
 * read side: a read callback over struct filter_in (zero-copy), or an fd */
struct arc_io {
  struct archive* ar; /* NULL: not open */
  struct filter_in* in; /* read callback source, NULL for an fd */
  size_t held;          /* bytes the last callback returned, skipped by the next one */
};

/* opens io for reading with every format and filter libarchive supports.
 * in != NULL: the bytes come from filter_in_peek()/filter_in_skip() (a chain, stdin,
 * operands); in == NULL: from fd, in blocks of 10240. 0 ok, -1 failed (io->ar is
 * then NULL and nothing is left to close)
 *
 *   struct arc_io*     io   zeroed by the caller
 *   struct filter_in*  in   NULL: read fd
 *   int                fd   used when in is NULL
 * ----------------------------------------------------------------------- */
int arc_io_open_read(struct arc_io* io, struct filter_in* in, int fd);

/* closes and frees the libarchive handle; io is zeroed afterwards. safe on a closed io */
void arc_io_close(struct arc_io* io);

#endif /* HAVE_LIBARCHIVE */
#endif /* ARCHIVE_H */
