#ifndef ARCHIVE_H
#define ARCHIVE_H

/* the code tar, cpio, zip, unzip and pax share, on top of libarchive.
 * design: doc/tar-plan.md. Everything is prefixed arc_ (libarchive's own
 * names start with archive_) and compiled only with HAVE_LIBARCHIVE. */

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "filter.h"
#include <stddef.h>
#include <time.h>
#include <unistd.h>
#include "lib/stralloc.h"
#include "../text/dfa.h"

struct archive;
struct archive_entry;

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
 * operands); in == NULL: from fd, in blocks of 10240. 0 ok, -1 failed (io->ar then
 * holds the message, archive_error_string(io->ar); arc_io_close() frees it)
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

/* the archive format of a writer made by arc_io_new_write(), before arc_io_open_write():
 * "v7" "ustar" "oldgnu" "gnu" "pax" "posix"; NULL is gnu, GNU tar's default. 0 ok, -1 unknown */
int arc_format_by_name(struct arc_io* io, const char* name);

/* adds an output compression to a writer made by arc_io_new_write(), before
 * arc_io_open_write(): name is libarchive's ("gzip" "bzip2" "xz" "compress" "lzma" "lzip" "lzop" "lz4" "zstd"
 * ...), program a command that filters the stream ("-I PROG"). 0 ok, -1 not supported
 * (the message is archive_error_string(io->ar)) */
int arc_filter_by_name(struct arc_io* io, const char* name);
int arc_filter_by_program(struct arc_io* io, const char* cmd);

/* the filter a file name suffix asks for ("a.tar.gz", "a.tgz" -> "gzip"), NULL: none */
const char* arc_filter_ext(const char* path);

/* closes and frees the libarchive handle and the chunk; io is zeroed afterwards.
 * safe on a closed io */
void arc_io_close(struct arc_io* io);

/* what --owner --group --numeric-owner --mode --mtime make of an entry that is written */
/* no user and group database on these (builtin_id.c does the same) */
#if defined(_WIN32) || defined(__wasi__) || defined(__wasm__)
#define ARC_NO_PASSWD 1
#endif

struct arc_override {
  const char* uname;   /* --owner NAME (NULL: look the id up) */
  const char* gname;   /* --group NAME */
  const char* mode;    /* --mode CHANGES */
  int64_t uid, gid;
  time_t mtime;
  unsigned set_uid : 1, set_gid : 1, set_mtime : 1;
  unsigned numeric : 1;  /* --numeric-owner: no user or group names */
};

/* chmod-style CHANGES ("0644", "go-w", "a+rX,u=rw") on mode, no umask. 0 ok, -1 invalid */
int arc_mode_apply(const char* spec, unsigned* mode, int is_dir);

/* name -> newest mtime of the members of an archive, for -u. open addressing, one name buffer */
struct arc_idx_slot {
  size_t off, len;     /* the name in ix->names (len 0: empty slot) */
  time_t mtime;
};

struct arc_idx {
  struct arc_idx_slot* slot;
  size_t cap, used;    /* cap is a power of two */
  stralloc names;
};

size_t arc_idx_hash(const char* name, size_t n);
int arc_idx_add(struct arc_idx* ix, const char* name, time_t mtime);
int arc_idx_get(const struct arc_idx* ix, const char* name, time_t* mtime);
int arc_idx_load(struct arc_idx* ix, const char* path);
void arc_idx_free(struct arc_idx* ix);

/* rewrite of an archive file: the old one is read, what is kept goes to a temp file
 * NAME.XXXXXX beside it, and arc_rewrite_finish() renames it over the original, so the
 * original is untouched after any failure. compressed archives are refused */
struct arc_rewrite {
  struct arc_io rd;             /* the old archive */
  struct arc_io* wr;            /* the new archive (the caller's writer, fd = the temp file) */
  struct archive_entry* entry;  /* the entry being copied */
  const char* path;             /* the original */
  char* tmp;                    /* the temp file */
  const char* err;              /* what failed */
  mode_t mode;                  /* the original's permissions, for the new one */
  int rfd, wfd;
  unsigned pending : 1;         /* entry is read but not yet copied (the first one) */
  unsigned open : 1;            /* the data of entry is being copied */
  unsigned done : 1;            /* the old archive is copied */
  unsigned renamed : 1;
};

/* wr is zeroed by the caller; bs is the record size in bytes. a missing path is a new archive.
 * 0 ok, -1 failed (rw->err; arc_rewrite_abort() cleans up) */
int arc_rewrite_open(struct arc_rewrite* rw, struct arc_io* wr, const char* path, int bs);

/* copies one header or data block of the old archive; keep (may be NULL) says whether an
 * entry stays. 1 call again, 0 the old archive is copied, -1 failed */
int arc_rewrite_step(struct arc_rewrite* rw, int (*keep)(void* ctx, struct archive_entry* e), void* ctx);

/* the next source of a catenation: the entries of the archive at path follow the ones copied.
 * 0 ok, -1 failed (rw->err) */
int arc_rewrite_next(struct arc_rewrite* rw, const char* path);

/* writes the trailer and renames the temp file over the original. 0 ok, -1 failed */
int arc_rewrite_finish(struct arc_rewrite* rw);

/* drops the temp file and closes everything. safe after arc_rewrite_finish() and on a zeroed rw */
void arc_rewrite_abort(struct arc_rewrite* rw);

/* resumable disk -> archive walk: one root at a time (a file or a tree), advanced by
 * arc_add_step() in slices, so a step() never holds more than a slice of one file */
struct arc_add {
  struct arc_io* io;            /* the writer the entries go to */
  struct arc_sel* sel;          /* pattern filter, or NULL for everything */
  struct archive* da;           /* the disk reader; kept after a failure for err */
  struct archive_entry* entry;  /* a regular file whose data is still to copy */
  const char* err;              /* the libarchive message of the last failure (valid until the next arc_add_path) */
  struct archive_entry* last;   /* the header arc_add_step() just wrote, else NULL (for -v) */
  const char* root;             /* the root being walked (the caller keeps it alive) */
  const char* errname;          /* soft failure: the member that could not be read */
  int errnum;                   /* soft failure: its errno */
  unsigned soft : 1;            /* arc_add_step() returned 1 after a failure on one member (err, errname) */
  unsigned open : 1;            /* a root is being walked */
  const char* warn;             /* a message that is no failure ("Removing leading `/' ..."), given once */
  struct arc_override ov;       /* owner, group, mode and mtime of what is written */
  struct arc_xform* xf;         /* --transform, or NULL */
  stralloc tb;                  /* a name after --transform */
  const struct arc_idx* newer_than; /* -u: only what is newer than the member of that name is written */
  stralloc src;                 /* --remove-files: the source path of the member being copied */
  stralloc dirs;                /* --remove-files: directories written, NUL separated, removed when the root is done */
  unsigned remove : 1;          /* --remove-files: delete what was archived */
  unsigned no_recurse : 1;      /* do not descend into a directory root */
  unsigned deref : 1;           /* -h: a symlink is archived as what it points at */
  unsigned one_fs : 1;          /* --one-file-system: do not cross into another mount */
  unsigned absolute : 1;        /* -P: names keep their leading "/" and "../" */
  unsigned warned : 1;          /* warn was given */
  char wbuf[96];                /* the text of warn */
};

void arc_add_init(struct arc_add* add, struct arc_io* io, struct arc_sel* sel);

/* starts walking root (descending into directories). call it only when no root is
 * being walked (arc_add_step() returned 0 or -1). 0 ok, -1 failed (add->err) */
int arc_add_path(struct arc_add* add, const char* root);

/* applies add->ov to an entry about to be written */
void arc_add_override(struct arc_add* add, struct archive_entry* e);

/* does at most one header or budget (<= 65536) bytes of file data. 1: call again,
 * 0: the root is done, -1: it failed (add->err) and is abandoned */
int arc_add_step(struct arc_add* add, size_t budget);

/* releases the disk reader. safe when idle */
void arc_add_free(struct arc_add* add);

/* selection: include/exclude patterns, --newer, --after-date, --before-date.
 * flags for arc_sel_add: */
#define ARC_SEL_ANCHORED (1 << 0)  /* pattern must match from the start */
#define ARC_SEL_WILD (1 << 1)      /* wildcard expansion (default for --exclude) */
#define ARC_SEL_SLASH (1 << 2)     /* * and ? match / (default, cleared by --no-wildcards-match-slash) */

struct arc_sel {
  struct {
    char* pat;
    unsigned excl : 1;
    unsigned used : 1;
    unsigned anchored : 1;
    unsigned wild : 1;
    unsigned slash : 1;
  } *p;
  size_t n, cap;
  time_t newer;
  unsigned has_newer : 1;
  unsigned newer_mtime : 1; /* the date is for the mtime only (--newer-mtime) */
};

void arc_sel_init(struct arc_sel* sel);
void arc_sel_free(struct arc_sel* sel);
int arc_sel_add(struct arc_sel* sel, const char* pat, int excl, unsigned flags);
int arc_sel_match(struct arc_sel* sel, const char* name);
int arc_sel_old(struct arc_sel* sel, time_t mtime, time_t ctime);
const char* arc_sel_unmatched(struct arc_sel* sel, size_t* i);

/* resumable extraction of the reader's members to disk (archive_write_disk),
 * one header or one data block per call. refuses what escapes the base:
 * "..", absolute names (the "/" is stripped), writes through symlinks */
struct arc_ext {
  struct archive* ar;           /* the reader that owns entry */
  struct archive* dw;           /* the disk writer */
  struct archive_entry* entry;  /* the member being extracted */
  const char* base;             /* directory the names are below, or NULL */
  const char* err;              /* last failure of this call, NULL: none (valid until the next call) */
  const char* warn;             /* a message that is no failure: leading "/" stripped, printed once */
  stralloc pb;                  /* base + name */
  stralloc xb;                  /* a name after arc_name_xform */
  stralloc tb;                  /* a name after --transform */
  struct arc_xform* xf;         /* --transform, or NULL */
  int strip;                    /* --strip-components */
  stralloc nb;                  /* the member name as the messages show it (no base) */
  const void* ubuf;             /* to_unit: the block arc_ext_data() just read (valid until the next call) */
  size_t ulen;
  size_t rel;                   /* where the member name starts in pb */
  unsigned open : 1;            /* the data of entry is not copied yet */
  unsigned stripped : 1;        /* the name just checked had a leading "/" */
  unsigned warned : 1;          /* warn was given */
  unsigned absolute : 1;        /* -P: a leading "/" stays and ignores the base */
  unsigned keep : 1;            /* an existing non-directory is an error (tar -k) */
  unsigned to_unit : 1;         /* -O: the data goes to ubuf/ulen, nothing is written to disk */
};

/* prints "who: name: msg" (the parts that are not NULL) to fd 2 in one write and raises
 * *status to level: 0 ok, 1 files differ or changed, 2 fatal. returns level */
int arc_write_err(const char* s, size_t n);
int arc_err(int* status, int level, const char* who, const char* name, const char* msg);

/* --transform 's/re/repl/[gixN]': a list applied to member names in turn */
struct arc_xform_item {
  struct dfa d;
  struct dfa_repl* r;
  unsigned nth;
  unsigned global : 1;
};

struct arc_xform {
  struct arc_xform_item* item;
  size_t n, cap;
};

/* adds one expression. 0 ok, -1 invalid (*err says why) */
int arc_xform_add(struct arc_xform* x, const char* expr, const char** err);

/* name through every transform: the result in out when one matched, else name itself */
const char* arc_xform_apply(struct arc_xform* x, stralloc* out, const char* name);
void arc_xform_free(struct arc_xform* x);

/* the name without its first strip components (and a leading "/"). flags is for the
 * name transforms to come. 1 ok in out, 0 the name has too few components */
int arc_name_xform(stralloc* out, const char* name, unsigned flags, int strip);

/* flags: ARCHIVE_EXTRACT_* (PERM | TIME ...), plus ARC_EXT_NUMERIC: user and group
 * names of the archive are not looked up. 0 ok, -1 failed */
#define ARC_EXT_NUMERIC (1 << 30)
int arc_ext_init(struct arc_ext* ext, struct archive* ar, const char* base, int flags);

/* starts extracting the member the reader is at: 1 its data follows (call arc_ext_data
 * until 0), 0 refused or failed (err), the reader still has to skip its data */
int arc_ext_begin(struct arc_ext* ext, struct archive_entry* entry);

/* copies one block of the member's data: 1 call again, 0 the member is done (err on failure) */
int arc_ext_data(struct arc_ext* ext);

/* frees the writer. safe on a zeroed or freed ext */
void arc_ext_free(struct arc_ext* ext);

/* one line of a listing, ending in a newline, appended to out.
 *   ARC_LIST_NAME    d/a
 *   ARC_LIST_GNU_TV  -rw-r--r-- user/group      2 2026-12-17 02:54 d/a
 * ugw is the running width of "user/group size" (>= 19, only grows), may be NULL.
 * 0 ok, -1 out of memory */
#define ARC_LIST_NAME 0
#define ARC_LIST_GNU_TV 1
#define ARC_LIST_UTC 0x100 /* or'ed into the style: times in UTC */

int arc_list_line(stralloc* out, struct archive_entry* e, int style, size_t* ugw);

/* name list reader for -T / --files-from / -0
 * reads from a filter_in (upstream) or opens path ("-" = the filter input).
 * delimiter: "\n" (a trailing "\r" is NOT stripped, GNU) or NUL.
 * names longer than any chunk are assembled in n->cur. */
struct arc_names {
  struct filter_in* in;   /* upstream (NULL for file) */
  int fd;                 /* file descriptor when in is NULL */
  char buf[4096];         /* read buffer for fd */
  size_t pos, end;        /* unread part of buf */
  stralloc cur;           /* assembled name */
  unsigned nul : 1;       /* NUL delimiter */
  unsigned eof : 1;       /* end of input */
};

/* opens a name list from in (upstream, chain), path (file), or both (path overrides in when not NULL).
 * path "-" means the filter input (stdin/upstream). 0 ok, -1 failed. */
int arc_names_open(struct arc_names* n, struct filter_in* in, const char* path, int nul);

/* returns 1 with the next non-empty name in *p (length in *len), 0 at end, -1 on error.
 * the pointer is valid until the next arc_names_next or arc_names_close. */
int arc_names_next(struct arc_names* n, const char** p, size_t* len);

/* closes and frees. safe on a closed arc_names. */
void arc_names_close(struct arc_names* n);

#endif /* HAVE_LIBARCHIVE */
#endif /* ARCHIVE_H */
