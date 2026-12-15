/*
 * tar builtin — libarchive-backed tar filter.
 *
 * BUILTIN_TAR, wired through cmake/LibArchive.cmake. -t/-x read the archive from the
 * filter input (a chain, stdin) through arc_io; doc/tar-plan.md has the plan.
 * The filter entry is tar_filter (sixth column of the table row).
 */

#include "../../builtin.h"
#include "../../filter.h"
#include "../../archive.h"
#include "../../fdtable.h"
#include "../../../lib/open.h"
#include "../../../lib/shell.h"
#include "../../../lib/str.h"
#include "../../../lib/byte.h"
#include "../../../lib/fmt.h"
#include "../../../lib/alloc.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#include <stdarg.h>
#include "../../../lib/stralloc.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* context carried through the filter */

struct tar_ctx {
  struct filter_in in; /* MUST BE FIRST: filter input state */
  struct archive* ar;  /* libarchive handle */
  struct arc_io io;    /* -t/-x: the reader that owns ar */
  int mode;            /* 'c' create, 'x' extract, 't' list */
  int verbose;         /* -v */
  int fd;              /* archive fd: -1=stdio, -3=file (path in archive_path), >=0=open fd */
  char* cwd;           /* -C directory (or NULL), points into argv - do not free */
  stralloc lb;         /* -t: one listed name plus newline */
  stralloc pb;         /* -x -C: the member name below the directory */
  char** paths;        /* create: operands to add (NULL: read the list from stdin) */
  int afd;             /* fd opened for -f file, closed with the archive */
  char* archive_path;  /* archive file path for -f file (points into argv) */
  char* old_cwd;       /* saved cwd for -C restore (must free) */
  char** members;      /* member operands (for -x/-t), NULL-terminated */
  int null_input;      /* -0 / --null : NUL-delimited file list only */
  int status;          /* final exit status */
  int create_done;     /* create: archive finalised and emitted */
  int opened;          /* the archive was opened (or failed to) */
  int nent;            /* -x/-t: headers read so far */
  int started;         /* create: started writing */
  int finished;        /* extract/list: finished reading */
  int had_error;       /* error flag */
};

/* ------------------------------------------------------------------ */
/* forward */

static int tar_setup(void* ctxv);
static int tar_step(void* ctxv, const char** unit, size_t* len);
static void tar_finish(void* ctxv);
static int tar_status(void* ctxv);
static int tar_option(void* ctxv, int ch);
static int tar_each(void* ctxv, const char* src);
#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
static int tar_add_file_to_archive(struct tar_ctx* t, const char* path);
#endif

/* ------------------------------------------------------------------ */
/* filter_ops table */

const struct filter_ops tar_ops = {
    .opts = "cxtvC:f:0",
    .longopts = "create=c extract=x list=t verbose=v directory=C file=f null=0",
    .size = sizeof(struct tar_ctx),
    .option = tar_option,
    .setup = tar_setup,
    .step = tar_step,
    .status = tar_status,
    .finish = tar_finish,
    .each = tar_each,
    .permute = 1,
};

FILTER_BUILTIN(tar)
const struct builtin_filter filter_tar = {&tar_ops};

/* ------------------------------------------------------------------ */
/* helpers */

/* Minimal error printer. Every tar_error() call site uses %s only, so we
 * handle just that conversion and emit via write(2, ...) — no stdio. */
static void
tar_error(struct tar_ctx* t, const char* fmt, ...) {
  char buf[1024];
  size_t pos = 0;
  va_list ap;
  va_start(ap, fmt);

  for(const char* f = fmt; *f && pos < sizeof(buf) - 1; f++) {
    if(*f == '%' && f[1] == 's') {
      const char* s;

      if(!(s = va_arg(ap, const char*)))
        s = "(null)";

      size_t slen = str_len(s), avail = sizeof(buf) - 1 - pos;

      if(slen > avail)
        slen = avail;

      byte_copy(buf + pos, slen, s);
      pos += slen;
      f++; /* skip 's' */
    } else {
      buf[pos++] = *f;
    }
  }

  va_end(ap);

  if(pos < sizeof(buf) - 1)
    buf[pos++] = '\n';

  write(STDERR_FILENO, buf, pos);
  t->status = 2;
}

static int
tar_open_archive(struct tar_ctx* t) {
#if !defined(HAVE_LIBARCHIVE) || !HAVE_LIBARCHIVE
  tar_error(t, "tar: libarchive not available");
  return -1;
#else
  struct archive* ar = NULL;
  int r;

  if(t->mode == 'c') {
    if(!(ar = archive_write_new())) {
      tar_error(t, "tar: archive_write_new failed");
      return -1;
    }

    if((r = archive_write_set_format_pax_restricted(ar)) != ARCHIVE_OK) {
      tar_error(t, "tar: set format failed: %s", archive_error_string(ar));
      archive_write_free(ar);
      return -1;
    }

    r = archive_write_open_fd(ar, t->afd > 0 ? t->afd : t->fd >= 0 ? t->fd : fd_out->e);
  } else {
    /* -f FILE reads its fd, otherwise the archive is the filter input (stdin, a chain) */
    if(arc_io_open_read(&t->io, t->afd > 0 ? NULL : &t->in, t->afd) != 0) {
      tar_error(t, "tar: open archive failed");
      return -1;
    }

    t->ar = t->io.ar;
    return 0;
  }

  if(r != ARCHIVE_OK) {
    tar_error(t, "tar: open archive failed: %s", archive_error_string(ar));

    archive_write_free(ar);
    return -1;
  }

  t->ar = ar;
  return 0;
#endif
}

static void
tar_close_archive(struct tar_ctx* t) {
#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
  if(t->ar) {
    if(t->mode == 'c') {
      archive_write_close(t->ar);
      archive_write_free(t->ar);
    } else
      arc_io_close(&t->io);

    t->ar = NULL;
  }

  if(t->archive_path && t->afd > 0) {
    close(t->afd);
    t->afd = 0;
  }
#endif
}

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
/* add one path to the create-mode archive: the libarchive write API has no
 * archive_write_add_file, so we open the path as a disk reader, take the
 * disk entry, and stream it through the write archive ourselves */
static int
tar_add_file_to_archive(struct tar_ctx* t, const char* path) {
  struct archive* da;

  if(!(da = archive_read_disk_new())) {
    tar_error(t, "tar: archive_read_disk_new failed");
    return -1;
  }

  int rc = 0;

  if(archive_read_disk_set_standard_lookup(da) != ARCHIVE_OK || archive_read_disk_open(da, path) != ARCHIVE_OK) {
    tar_error(t, "tar: %s: %s", path, archive_error_string(da));
    rc = -1;
    goto cleanup;
  }

  struct archive_entry* entry;
  char buf[65536];

  for(;;) {
    int r;

    if((r = archive_read_next_header(da, &entry)) < 0) {
      tar_error(t, "tar: %s: %s", path, archive_error_string(da));
      rc = -1;
      break;
    }

    if(r == ARCHIVE_EOF)
      break;

    if(archive_read_disk_can_descend(da))
      archive_read_disk_descend(da);

    if(archive_write_header(t->ar, entry) != ARCHIVE_OK) {
      tar_error(t, "tar: %s: %s", path, archive_error_string(t->ar));
      rc = -1;
      break;
    }

    if(S_ISREG(archive_entry_mode(entry))) {
      for(;;) {
        la_ssize_t rd;

        if((rd = archive_read_data(da, buf, sizeof(buf))) < 0) {
          tar_error(t, "tar: %s: %s", path, archive_error_string(da));
          rc = -1;
          break;
        }

        if(rd == 0)
          break;

        if(archive_write_data(t->ar, buf, (size_t)rd) < 0) {
          tar_error(t, "tar: %s: %s", path, archive_error_string(t->ar));
          rc = -1;
          break;
        }
      }

      if(rc != 0)
        break;
    }

    if(archive_write_finish_entry(t->ar) != ARCHIVE_OK) {
      tar_error(t, "tar: %s: %s", path, archive_error_string(t->ar));
      rc = -1;
      break;
    }
  }

cleanup:
  archive_read_free(da);
  return rc;
}
#endif

/* ------------------------------------------------------------------ */
/* option handler */

static int
tar_option(void* ctxv, int ch) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  switch(ch) {
    case 'c':
    case 'x':
    case 't':
      if(t->mode) {
        tar_error(t, "tar: only one of -c, -x, -t allowed");
        return -1;
      }

      t->mode = ch;
      break;

    case 'v': t->verbose = 1; break;
    case 'C': t->cwd = shell_optarg; break;
    case 'f':
      if(str_equal(shell_optarg, "-")) {
        t->fd = -1; /* stdio */
        t->archive_path = NULL;
      } else {
        t->archive_path = shell_optarg;
        t->fd = -3; /* file mode, path stored in archive_path */
      }
      break;

    case '0': t->null_input = 1; break;
    default: tar_error(t, "tar: usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]"); return -1;
  }

  return 0;
}

/* ------------------------------------------------------------------ */
/* each: called once per non-option operand (member names for -x/-t) */

static int
tar_each(void* ctxv, const char* src) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;

  if(src) {
    /* collect member operands for -x/-t */
    int n = 0;
    char** nm;

    while(t->members && t->members[n])
      n++;

    if(!(nm = alloc_re(t->members, (n + 2) * sizeof(char*)))) {
      tar_error(t, "tar: out of memory");
      return -1;
    }

    t->members = nm;
    t->members[n] = str_ndup(src, str_len(src));
    t->members[n + 1] = NULL;
  }

  return 0;
}

/* ------------------------------------------------------------------ *
 * setup: validate options and open archive                           *
 * ------------------------------------------------------------------ */
static int
tar_setup(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;

  if(!t->mode || t->fd == -2) {
    tar_error(t, "tar: usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]");
    return -1;
  }

  t->paths = t->in.files;

  if(t->mode != 'c' && t->paths) { /* -x/-t: the operands name members */
    for(; *t->paths; t->paths++)
      if(tar_each(t, *t->paths) != 0)
        return -1;

    t->paths = NULL;
  }

  /* -f file: opened before -C, as GNU tar does: a relative name is relative to the caller's directory */
  if(t->archive_path) {
    int fl = t->mode == 'c' ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY;

    if((t->afd = open(t->archive_path, fl, 0666)) < 0) {
      tar_error(t, "tar: %s: %s", t->archive_path, strerror(errno));
      t->afd = 0;
      return -1;
    }
  }

  /* -x: -C is applied to the member names, not to the process: the archive may be
     produced lazily by an upstream stage that still has to open files in the old cwd */
  if(t->cwd && t->mode != 'c') {
    struct stat st;
    int e = stat(t->cwd, &st) != 0 ? errno : S_ISDIR(st.st_mode) ? 0 : ENOTDIR;

    if(e) {
      tar_error(t, "tar: cannot chdir to %s: %s", t->cwd, strerror(e));
      return -1;
    }
  } else if(t->cwd) {
    /* -c: chdir, saving getcwd() to restore in tar_finish */
    if(!(t->old_cwd = getcwd(NULL, 0))) {
      tar_error(t, "tar: getcwd failed: %s", strerror(errno));
      return -1;
    }

    if(chdir(t->cwd) != 0) {
      tar_error(t, "tar: cannot chdir to %s: %s", t->cwd, strerror(errno));
      return -1;
    }
  }

  /* the archive itself is opened by the first step: a bad one is a status 1, not a usage error */

  /* initialize filter input (upstream pipeline data) */
  filter_in_init(&t->in, t->in.errargv, NULL, t->in.upstream);

  return 0;
}

/* ------------------------------------------------------------------ */
/* step: produce/consume one buffer unit */

static int
tar_step(void* ctxv, const char** unit, size_t* len) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  const char* p;
  ssize_t n;

  *unit = "";
  *len = 0; /* "return 1" without a unit of its own must not repeat the last one */

  if(!t->opened) {
    t->opened = 1;

    if(tar_open_archive(t) != 0) {
      t->status = 1;
      t->finished = 1;
      return 0;
    }
  }

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
  if(t->mode == 'c') {
    /* create mode: read file list from upstream, add files to archive */
    if(t->finished)
      return 0;

    if(!t->started)
      t->started = 1;

    if(t->paths) { /* operands: add each, then finish */
      for(; *t->paths; t->paths++)
        if(tar_add_file_to_archive(t, *t->paths) != 0) {
          t->status = 1;
          t->had_error = 1;
        }

      tar_close_archive(t);
      t->finished = 1;
      return 0;
    }

    if((n = filter_in_peek(&t->in, &p)) < 0) {
      t->had_error = 1;
      return 0;
    }

    if(n > 0) {
      /* parse file list (NUL or newline separated) */
      size_t pos = 0;

      while(pos < (size_t)n) {
        size_t start = pos;
        char delim = t->null_input ? '\0' : '\n';

        while(pos < (size_t)n && p[pos] != delim)
          pos++;

        if(pos > start) {
          char* path;

          if((path = str_ndup(p + start, pos - start))) {
            struct stat st;

            if(stat(path, &st) == 0) {
              if(tar_add_file_to_archive(t, path) != 0) {
                t->status = 1;
                t->had_error = 1;
              }
            } else {
              tar_error(t, "tar: cannot stat %s: %s", path, strerror(errno));
              t->status = 1;
            }

            alloc_free(path);
          }
        }

        if(pos < (size_t)n && p[pos] == delim)
          pos++;
      }

      filter_in_skip(&t->in, n);
      return 1; /* more input may come */
    } else {
      /* EOF from upstream - finalize archive */
      tar_close_archive(t);
      t->finished = 1;
      return 0; /* done */
    }

  } else if(t->mode == 'x') {
    struct archive_entry* entry;
    int r, match = 0;
    const char* name;

    /* extract mode */
    if(t->finished)
      return 0;

    if((r = archive_read_next_header(t->ar, &entry)) == ARCHIVE_EOF) {
      if(!t->nent && archive_filter_bytes(t->ar, -1) == 0) {
        tar_error(t, "tar: empty archive file");
        t->status = 1;
      }

      t->finished = 1;
      return 0;
    }

    t->nent++;

    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: read header failed: %s", archive_error_string(t->ar));
      t->status = 1;
      t->finished = 1;
      return 0;
    }

    if(!(name = archive_entry_pathname(entry)))
      return 1;

    if(!t->members || !t->members[0]) {
      match = 1;
    } else {
      for(int i = 0; t->members[i]; i++) {
        if(str_equal(name, t->members[i]) || str_diffn(name, t->members[i], str_len(t->members[i])) == 0) {
          match = 1;
          break;
        }
      }
    }

    if(match) {
      size_t nlen = str_len(name);

      if(name[0] == '/' || byte_findb(name, nlen, "..", 2) < nlen) {
        tar_error(t, "tar: skipping unsafe path %s", name);
      } else {
        if(t->cwd) {
          const char* hl = archive_entry_hardlink(entry);

          t->pb.len = 0;
          stralloc_cats(&t->pb, t->cwd);
          stralloc_catc(&t->pb, '/');
          stralloc_cats(&t->pb, name);
          stralloc_nul(&t->pb);
          archive_entry_set_pathname(entry, t->pb.s);

          if(hl) {
            t->pb.len = 0;
            stralloc_cats(&t->pb, t->cwd);
            stralloc_catc(&t->pb, '/');
            stralloc_cats(&t->pb, hl);
            stralloc_nul(&t->pb);
            archive_entry_set_hardlink(entry, t->pb.s);
          }

          name = archive_entry_pathname(entry); /* the old string is gone */
        }

        if(archive_read_extract(t->ar, entry, ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_TIME) != ARCHIVE_OK) {
          tar_error(t, "tar: extract %s failed: %s", name, archive_error_string(t->ar));
          t->status = 1;
        }
      }
    } else {
      archive_read_data_skip(t->ar);
    }

    return 1; /* more members to come */
  } else {    /* 't' list mode */
    struct archive_entry* entry;
    int r, match = 0;
    const char* name;

    if(t->finished)
      return 0;

    if((r = archive_read_next_header(t->ar, &entry)) == ARCHIVE_EOF) {
      if(!t->nent && archive_filter_bytes(t->ar, -1) == 0) {
        tar_error(t, "tar: empty archive file");
        t->status = 1;
      }

      t->finished = 1;
      return 0;
    }

    t->nent++;

    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: read header failed: %s", archive_error_string(t->ar));
      t->status = 1;
      t->finished = 1;
      return 0;
    }

    if(!(name = archive_entry_pathname(entry)))
      return 1;

    if(!t->members || !t->members[0]) {
      match = 1;
    } else {
      for(int i = 0; t->members[i]; i++) {
        if(str_equal(name, t->members[i]) || str_diffn(name, t->members[i], str_len(t->members[i])) == 0) {
          match = 1;
          break;
        }
      }
    }

    if(match) {
      if(t->verbose) {
        mode_t mode = archive_entry_mode(entry);
        int64_t size = archive_entry_size(entry);
        time_t mtime = archive_entry_mtime(entry);
        struct tm* tm = localtime(&mtime);
        static char line[1024];
        char ts[32], *w = line, *end = line + sizeof(line) - 1;

        strftime(ts, sizeof(ts), "%b %d %H:%M", tm);

        /* permissions: 6-digit zero-padded octal */
        {
          char obuf[FMT_8LONG];
          size_t olen = fmt_8long(obuf, (unsigned long)(mode & 0777));

          for(size_t z = olen; z < 6 && w < end; z++)
            *w++ = '0';

          if((size_t)(end - w) >= olen) {
            byte_copy(w, olen, obuf);
            w += olen;
          }
        }

        if(w < end)
          *w++ = ' ';

        /* size in decimal */
        {
          char sbuf[FMT_LONG];
          size_t slen = fmt_longlong(sbuf, (int64)size);

          if((size_t)(end - w) >= slen) {
            byte_copy(w, slen, sbuf);
            w += slen;
          }
        }

        if(w < end)
          *w++ = ' ';

        /* mtime: "%b %d %H:%M" */
        {
          size_t tlen = str_len(ts);

          if((size_t)(end - w) >= tlen) {
            byte_copy(w, tlen, ts);
            w += tlen;
          }
        }

        if(w < end)
          *w++ = ' ';

        /* name */
        {
          size_t nlen = str_len(name);
          size_t avail = (size_t)(end - w);
          if(nlen > avail)
            nlen = avail;
          byte_copy(w, nlen, name);
          w += nlen;
        }

        if(w < end)
          *w++ = '\n';

        *unit = line;
        *len = (size_t)(w - line);
        return 1;
      } else {
        t->lb.len = 0;
        stralloc_cats(&t->lb, name);
        stralloc_catc(&t->lb, '\n');
        *unit = t->lb.s;
        *len = t->lb.len;
        return 1;
      }
    }

    archive_read_data_skip(t->ar);
    return 1; /* continue to next entry */
  }
#endif

  return 0;
}

/* ------------------------------------------------------------------ */

static void
tar_finish(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  tar_close_archive(t);
  stralloc_free(&t->lb);
  stralloc_free(&t->pb);
  filter_in_close(&t->in);

  if(t->old_cwd) {
    if(chdir(t->old_cwd) != 0)
      t->status = 1;

    free(t->old_cwd); /* from getcwd(NULL, 0) */
  }

  /* t->cwd points into shell_optarg (argv), do not free */
  if(t->members) {
    for(int i = 0; t->members[i]; i++)
      alloc_free(t->members[i]);

    alloc_free(t->members);
  }
}

static int
tar_status(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  return t->status;
}

/* help text used by the builtin table */

const char help_tar[] = "    Create, extract, or list tar archives with automatic compression detection.\n"
                        "\n"
                        "    -c              create archive\n"
                        "    -x              extract archive\n"
                        "    -t              list archive contents\n"
                        "    -v              verbose (with -t shows permissions/size/date)\n"
                        "    -C dir          change to directory before operation\n"
                        "    -f file         archive file ('-' for stdio)\n"
                        "    -0              read NUL-terminated file list from stdin (with -c)\n"
                        "    member...       members to extract/list (default all)\n"
                        "\n"
                        "    Examples:\n"
                        "      tar -cf archive.tar dir/\n"
                        "      tar -xf archive.tar.gz\n"
                        "      find . -print0 | tar -c0f archive.tar\n";