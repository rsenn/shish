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
  unsigned wr : 1;      /* a writer */
  char* out;            /* writer without an fd: libarchive's blocks, handed back as one unit */
  size_t len, cap;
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

/* creates a writer (nothing is written yet): the caller then sets the format and the
 * filters on io->ar and calls arc_io_open_write(). allocates the output chunk once
 * (64 KiB + a block); it is reused for the whole run. 0 ok, -1 failed
 *
 *   struct arc_io*  io   zeroed by the caller
 * ----------------------------------------------------------------------- */
int arc_io_new_write(struct arc_io* io);

/* opens the writer: fd >= 0 writes there, fd < 0 collects every block in io->out
 * (io->len bytes), which the caller returns as the unit of its step() and clears
 * at the start of the next one with arc_io_reset(). 0 ok, -1 failed */
int arc_io_open_write(struct arc_io* io, int fd);

/* forgets the bytes collected so far (the previous unit is dead once step() runs again) */
void arc_io_reset(struct arc_io* io);

/* writes the end of the archive (trailer, compressor flush) into the output: the last
 * state of a step machine, since finish() cannot emit output. 0 ok, -1 failed */
int arc_io_finish(struct arc_io* io);

/* closes and frees the libarchive handle and the chunk; io is zeroed afterwards.
 * safe on a closed io */
void arc_io_close(struct arc_io* io);

#endif /* HAVE_LIBARCHIVE */
#endif /* ARCHIVE_H */
