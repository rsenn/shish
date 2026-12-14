/*
 * tar builtin — libarchive-backed tar filter.
 *
 * BUILTIN_TAR, extra tier, wired through cmake/LibArchive.cmake.
 * The filter entry is tar_filter (sixth column of the table row).
 */

#include "../../builtin.h"
#include "../../filter.h"
#include "../../fdtable.h"
#include "../../../lib/open.h"
#include "../../../lib/shell.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

/* ────────────────────────────────────────────────────────────────── */
/* context carried through the filter */

struct tar_ctx {
  struct filter_in in;      /* MUST BE FIRST: filter input state */
  struct archive* ar;       /* libarchive handle */
  int mode;                 /* 'c' create, 'x' extract, 't' list */
  int verbose;              /* -v */
  int fd;                   /* archive fd: -1=stdio, -3=file (path in archive_path), >=0=open fd */
  char* cwd;                /* -C directory (or NULL), points into argv - do not free */
  char* archive_path;       /* archive file path for -f file (points into argv) */
  char* old_cwd;            /* saved cwd for -C restore (must free) */
  char** members;           /* member operands (for -x/-t), NULL-terminated */
  int null_input;           /* -0 / --null : NUL-delimited file list only */
  int status;               /* final exit status */
  int create_done;          /* create: archive finalised and emitted */
  int started;              /* create: started writing */
  int finished;             /* extract/list: finished reading */
  int had_error;            /* error flag */
};

/* ────────────────────────────────────────────────────────────────── */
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

/* ────────────────────────────────────────────────────────────────── */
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
};

FILTER_BUILTIN(tar)
const struct builtin_filter filter_tar = {&tar_ops};

/* ────────────────────────────────────────────────────────────────── */
/* helpers */

static void
tar_error(struct tar_ctx* t, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fputc('\n', stderr);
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
    ar = archive_write_new();
    if(!ar) {
      tar_error(t, "tar: archive_write_new failed");
      return -1;
    }
    r = archive_write_set_format_pax_restricted(ar);
    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: set format failed: %s", archive_error_string(ar));
      archive_write_free(ar);
      return -1;
    }
    if(t->fd >= 0) {
      r = archive_write_open_fd(ar, t->fd);
    } else {
      r = archive_write_open_fd(ar, STDOUT_FILENO);
    }
  } else {
    ar = archive_read_new();
    if(!ar) {
      tar_error(t, "tar: archive_read_new failed");
      return -1;
    }
    r = archive_read_support_format_all(ar);
    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: support format failed: %s", archive_error_string(ar));
      archive_read_free(ar);
      return -1;
    }
    r = archive_read_support_filter_all(ar);
    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: support filter failed: %s", archive_error_string(ar));
      archive_read_free(ar);
      return -1;
    }
    if(t->fd >= 0) {
      r = archive_read_open_fd(ar, t->fd, 10240);
    } else {
      r = archive_read_open_fd(ar, STDIN_FILENO, 10240);
    }
  }

  if(r != ARCHIVE_OK) {
    tar_error(t, "tar: open archive failed: %s", archive_error_string(ar));
    if(t->mode == 'c')
      archive_write_free(ar);
    else
      archive_read_free(ar);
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
    } else {
      archive_read_close(t->ar);
      archive_read_free(t->ar);
    }
    t->ar = NULL;
  }
#endif
}

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE
/* add one path to the create-mode archive: the libarchive write API has no
 * archive_write_add_file, so we open the path as a disk reader, take the
 * disk entry, and stream it through the write archive ourselves */
static int
tar_add_file_to_archive(struct tar_ctx* t, const char* path) {
  struct archive* da = archive_read_disk_new();
  if(!da) {
    tar_error(t, "tar: archive_read_disk_new failed");
    return -1;
  }

  int rc = 0;
  if(archive_read_disk_set_standard_lookup(da) != ARCHIVE_OK ||
     archive_read_disk_open(da, path) != ARCHIVE_OK) {
    tar_error(t, "tar: %s: %s", path, archive_error_string(da));
    rc = -1;
    goto cleanup;
  }

  struct archive_entry* entry;
  char buf[65536];
  for(;;) {
    int r = archive_read_next_header(da, &entry);
    if(r < 0) {
      tar_error(t, "tar: %s: %s", path, archive_error_string(da));
      rc = -1;
      break;
    }
    if(r == ARCHIVE_EOF)
      break;

    if(archive_write_header(t->ar, entry) != ARCHIVE_OK) {
      tar_error(t, "tar: %s: %s", path, archive_error_string(t->ar));
      rc = -1;
      break;
    }
    if(S_ISREG(archive_entry_mode(entry))) {
      for(;;) {
        la_ssize_t rd = archive_read_data(da, buf, sizeof(buf));
        if(rd < 0) {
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

/* ────────────────────────────────────────────────────────────────── */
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
      if(strcmp(shell_optarg, "-") == 0) {
        t->fd = -1; /* stdio */
        t->archive_path = NULL;
      } else {
        t->archive_path = shell_optarg;
        t->fd = -3; /* file mode, path stored in archive_path */
      }
      break;
    case '0': t->null_input = 1; break;
    default:
      tar_error(t, "tar: usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]");
      return -1;
  }
  return 0;
}

/* ────────────────────────────────────────────────────────────────── */
/* each: called once per non-option operand (member names for -x/-t) */

static int
tar_each(void* ctxv, const char* src) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  if(src) {
    /* collect member operands for -x/-t */
    int n = 0;
    while(t->members && t->members[n]) n++;
    char** nm = realloc(t->members, (n + 2) * sizeof(char*));
    if(!nm) {
      tar_error(t, "tar: out of memory");
      return -1;
    }
    t->members = nm;
    t->members[n] = strdup(src);
    t->members[n + 1] = NULL;
  }
  return 0;
}

/* ────────────────────────────────────────────────────────────────── */
/* setup: validate options and open archive */

static int
tar_setup(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  /* filter_init already parsed options and called tar_option for each.
   * t->in.files now contains the operands (member names). */

  if(!t->mode || t->fd == -2) {
    tar_error(t, "tar: usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]");
    return -1;
  }

  /* chdir if -C was given, saving getcwd() to restore in tar_finish */
  if(t->cwd) {
    t->old_cwd = getcwd(NULL, 0);
    if(!t->old_cwd) {
      tar_error(t, "tar: getcwd failed: %s", strerror(errno));
      return -1;
    }
    if(chdir(t->cwd) != 0) {
      tar_error(t, "tar: cannot chdir to %s: %s", t->cwd, strerror(errno));
      return -1;
    }
  }

  /* open the archive */
  if(t->fd == -1) {
    /* stdio mode */
    if(t->mode == 'c') {
      t->ar = archive_write_new();
      if(!t->ar) {
        tar_error(t, "tar: archive_write_new failed");
        return -1;
      }
      if(archive_write_open_fd(t->ar, STDOUT_FILENO) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_write_open_fd failed: %s", archive_error_string(t->ar));
        archive_write_free(t->ar);
        t->ar = NULL;
        return -1;
      }
      if(archive_write_set_format_pax_restricted(t->ar) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_write_set_format_pax_restricted failed: %s", archive_error_string(t->ar));
        archive_write_free(t->ar);
        t->ar = NULL;
        return -1;
      }
    } else {
      t->ar = archive_read_new();
      if(!t->ar) {
        tar_error(t, "tar: archive_read_new failed");
        return -1;
      }
      if(archive_read_support_format_all(t->ar) != ARCHIVE_OK ||
         archive_read_support_filter_all(t->ar) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_read support failed: %s", archive_error_string(t->ar));
        archive_read_free(t->ar);
        t->ar = NULL;
        return -1;
      }
      if(archive_read_open_fd(t->ar, STDIN_FILENO, 4096) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_read_open_fd failed: %s", archive_error_string(t->ar));
        archive_read_free(t->ar);
        t->ar = NULL;
        return -1;
      }
    }
  } else {
    /* file mode */
    if(t->mode == 'c') {
      t->ar = archive_write_new();
      if(!t->ar) {
        tar_error(t, "tar: archive_write_new failed");
        return -1;
      }
      if(archive_write_open_filename(t->ar, t->archive_path) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_write_open_filename failed: %s", archive_error_string(t->ar));
        archive_write_free(t->ar);
        t->ar = NULL;
        return -1;
      }
      if(archive_write_set_format_pax_restricted(t->ar) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_write_set_format_pax_restricted failed: %s", archive_error_string(t->ar));
        archive_write_free(t->ar);
        t->ar = NULL;
        return -1;
      }
    } else {
      t->ar = archive_read_new();
      if(!t->ar) {
        tar_error(t, "tar: archive_read_new failed");
        return -1;
      }
      if(archive_read_support_format_all(t->ar) != ARCHIVE_OK ||
         archive_read_support_filter_all(t->ar) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_read support failed: %s", archive_error_string(t->ar));
        archive_read_free(t->ar);
        t->ar = NULL;
        return -1;
      }
      if(archive_read_open_filename(t->ar, t->archive_path, 4096) != ARCHIVE_OK) {
        tar_error(t, "tar: archive_read_open_filename failed: %s", archive_error_string(t->ar));
        archive_read_free(t->ar);
        t->ar = NULL;
        return -1;
      }
    }
  }

  return 0;
}

  if(t->cwd && chdir(t->cwd) != 0) {
    tar_error(t, "tar: cannot chdir to %s: %s", t->cwd, strerror(errno));
    return -1;
  }

  if(tar_open_archive(t) != 0)
    return -1;

  /* initialize filter input (upstream pipeline data) */
  filter_in_init(&t->in, t->in.errargv, NULL, t->in.upstream);

  return 0;
}

/* ────────────────────────────────────────────────────────────────── */
/* step: produce/consume one buffer unit */

static int
tar_step(void* ctxv, const char** unit, size_t* len) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  const char* p;
  ssize_t n;

#if !defined(HAVE_LIBARCHIVE) || !HAVE_LIBARCHIVE
  return 0;
#endif

  if(t->mode == 'c') {
    /* create mode: read file list from upstream, add files to archive */
    if(t->finished)
      return 0;

    if(!t->started) {
      t->started = 1;
    }

    n = filter_in_peek(&t->in, &p);
    if(n < 0) {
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
          char* path = strndup(p + start, pos - start);
          if(path) {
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
            free(path);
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
    /* extract mode */
    if(t->finished)
      return 0;

    struct archive_entry* entry;
    int r = archive_read_next_header(t->ar, &entry);
    if(r == ARCHIVE_EOF) {
      t->finished = 1;
      return 0;
    }
    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: read header failed: %s", archive_error_string(t->ar));
      t->status = 1;
      t->finished = 1;
      return 0;
    }

    const char* name = archive_entry_pathname(entry);
    if(!name)
      return 1;

    int match = 0;
    if(!t->members || !t->members[0]) {
      match = 1;
    } else {
      for(int i = 0; t->members[i]; i++) {
        if(strcmp(name, t->members[i]) == 0 || strncmp(name, t->members[i], strlen(t->members[i])) == 0) {
          match = 1;
          break;
        }
      }
    }

    if(match) {
      if(name[0] == '/' || strstr(name, "..") != NULL) {
        tar_error(t, "tar: skipping unsafe path %s", name);
      } else {
        if(archive_read_extract(t->ar, entry, ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_TIME) != ARCHIVE_OK) {
          tar_error(t, "tar: extract %s failed: %s", name, archive_error_string(t->ar));
          t->status = 1;
        }
      }
    } else {
      archive_read_data_skip(t->ar);
    }

    return 1; /* more members to come */

  } else { /* 't' list mode */
    if(t->finished)
      return 0;

    struct archive_entry* entry;
    int r = archive_read_next_header(t->ar, &entry);
    if(r == ARCHIVE_EOF) {
      t->finished = 1;
      return 0;
    }
    if(r != ARCHIVE_OK) {
      tar_error(t, "tar: read header failed: %s", archive_error_string(t->ar));
      t->status = 1;
      t->finished = 1;
      return 0;
    }

    const char* name = archive_entry_pathname(entry);
    if(!name)
      return 1;

    int match = 0;
    if(!t->members || !t->members[0]) {
      match = 1;
    } else {
      for(int i = 0; t->members[i]; i++) {
        if(strcmp(name, t->members[i]) == 0 || strncmp(name, t->members[i], strlen(t->members[i])) == 0) {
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
        char ts[32];
        strftime(ts, sizeof(ts), "%b %d %H:%M", tm);
        static char line[1024];
        snprintf(line, sizeof(line), "%06o %lld %s %s\n", mode & 0777, (long long)size, ts, name);
        *unit = line;
        *len = strlen(line);
        return 1;
      } else {
        *unit = name;
        *len = strlen(name);
        return 1;
      }
    }

    archive_read_data_skip(t->ar);
    return 1; /* continue to next entry */
  }
}

/* ────────────────────────────────────────────────────────────────── */

static void
tar_finish(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  tar_close_archive(t);
  filter_in_close(&t->in);
  /* t->cwd points into shell_optarg (argv), do not free */
  if(t->members) {
    for(int i = 0; t->members[i]; i++)
      free(t->members[i]);
    free(t->members);
  }
}

static int
tar_status(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  return t->status;
}

/* help text used by the builtin table */

const char help_tar[] =
    "    Create, extract, or list tar archives with automatic compression detection.\n"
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
