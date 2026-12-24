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
#include "../../interrupt.h"
#include "../../fdtable.h"
#include "../../../lib/open.h"
#include "../../../lib/shell.h"
#include "../../../lib/str.h"
#include "../../../lib/byte.h"
#include "../../../lib/fmt.h"
#include "../../../lib/alloc.h"

#include <archive.h>
#include <archive_entry.h>

#include "../../../lib/buffer.h"
#include "../../../lib/stralloc.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#ifndef ARC_NO_PASSWD
#include <grp.h>
#include <pwd.h>
#endif
#include "../../../lib/scan.h"
#include "../../../lib/date.h"

/* ------------------------------------------------------------------ */
/* context carried through the filter */

struct tar_cwd {
  char* dir; /* -C directory (points into argv - do not free) */
  int at;    /* nseen value when this -C was seen (operand index) */
};

struct tar_ctx {
  /* structures, largest alignment first: no holes between them */
  struct filter_in in;    /* MUST BE FIRST: filter input state */
  struct arc_io io;       /* the reader (-t/-x) or the writer (-c) that owns ar */
  struct arc_add add;     /* -c: the walk of the root being archived */
  struct arc_names names; /* -c: name list reader for -T/--files-from/-0 */
  struct arc_override ov; /* --owner --group --numeric-owner --mode --mtime */
  struct arc_sel sel;     /* pattern selection: includes and excludes */
  struct arc_ext ext;     /* -x: the disk writer and the member being extracted */
  struct arc_idx idx;     /* -u: the members the archive has */
  struct arc_xform xf;    /* --transform */
  struct arc_rewrite rw;  /* -r: the old archive being copied to the new one */
  stralloc lb;            /* -t: one listed name plus newline */
  stralloc pb;            /* -x -C: the member name below the directory */

  /* pointers and size_t */
  struct archive* ar;         /* libarchive handle */
  struct tar_cwd* cwdv;       /* array of -C directories with their at positions */
  char** paths;               /* create: operands to add (NULL: read the list from stdin) */
  char* archive_path;         /* archive file path for -f file (points into argv) */
  const char* name_list_path; /* -T/--files-from path ("-" = stdin) */
  const char* excl_list_path; /* -X/--exclude-from path */
  const char* format;         /* -H/--format, NULL: gnu */
  const char* comp;           /* -z -j -J -Z --zstd ...: libarchive's filter name */
  const char* prog;           /* -I PROG */
  size_t ugw;                 /* -tv: running width of the user/group size column */

  /* 4-byte integers */
  int mode;               /* 'c' create, 'x' extract, 't' list */
  int fd;                 /* archive fd: -1=stdio, -3=file (path in archive_path), >=0=open fd */
  int afd;                /* fd opened for -f file, closed with the archive */
  int ncwd;               /* number of entries in cwdv */
  int cwd_cap;            /* capacity of cwdv */
  int xflags;             /* -x: ARCHIVE_EXTRACT_* flags handed to arc_ext */
  int xset, xclr;         /* -x: flags the options force on / off over the defaults */
  int strip;              /* --strip-components */
  int occur;              /* --occurrence=N: only the Nth match of a member name is used (0: all) */
  int nseen;              /* --occurrence: matches seen */
  int bfactor;            /* -b: blocks of 512 bytes per record, 0: default */
  int nnames;             /* -c: roots read so far (none: refuse to write an empty archive) */
  int nent;               /* -x/-t: headers read so far */
  int file_idx;           /* create: index into files for cwd matching */
  int list_at;            /* operands before -T: they are archived first */
  int list_fd;            /* directory the list's -C lines lead to, 0: none */
  int status;             /* final exit status */
  unsigned int inc_flags; /* current flags for include patterns */
  unsigned int exc_flags; /* current flags for exclude patterns */

  /* one-bit flags, all in the same word */
  unsigned verbose : 1;     /* -v */
  unsigned no_recurse : 1;  /* --no-recursion: a directory root is archived alone */
  unsigned occ_done : 1;    /* --occurrence: the Nth member is being extracted, then the archive ends */
  unsigned utc : 1;         /* --utc: -tv times in UTC */
  unsigned totals : 1;      /* --totals */
  unsigned remove : 1;      /* --remove-files */
  unsigned ignore_fail : 1; /* --ignore-failed-read */
  unsigned deref : 1;       /* -h */
  unsigned absolute : 1;    /* -P */
  unsigned one_fs : 1;      /* --one-file-system */
  unsigned pax_attrs : 1;   /* --xattrs --acls --selinux: needs pax */
  unsigned to_stdout : 1;   /* -O: extracted data is the output */
  unsigned keep : 1;        /* -k: an existing file is an error, not skipped */
  unsigned rewriting : 1;   /* -r: archive_path is rewritten through rw */
  unsigned sel_init : 1;    /* whether sel has been initialized */
  unsigned null_input : 1;  /* -0 / --null : NUL-delimited file list only */
  unsigned autoc : 1;       /* -a: the filter follows the suffix of -f FILE */
  unsigned create_done : 1; /* create: the trailer was written */
  unsigned walking : 1;     /* create: a root is being walked */
  unsigned opened : 1;      /* the archive was opened (or failed to) */
  unsigned started : 1;     /* create: started writing */
  unsigned finished : 1;    /* extract/list: finished reading */
  unsigned hard_deref : 1;  /* --hard-dereference */
  unsigned listing : 1;     /* -c: the -T list is still to be read */
  unsigned list_cd : 1;     /* the next list line is the operand of a "-C" line */
};

/* ------------------------------------------------------------------ */
/* forward */

static int tar_setup(void* ctxv);
static int tar_step(void* ctxv, const char** unit, size_t* len);
static void tar_finish(void* ctxv);
static int tar_status(void* ctxv);
static int tar_option(void* ctxv, int ch);
static int tar_each(void* ctxv, const char* src);
static int tar_prepare(void* ctxv, int* argc, char*** argv);

/* ------------------------------------------------------------------ */
/* prepare: rewrite old-style "tar cvf ..." to "-c -v -f ..." */
/* ------------------------------------------------------------------ */
static int
tar_prepare(void* ctxv, int* argc, char*** argv) {
  char** av = *argv;
  if(*argc <= 1)
    return 0;

  /* old-style: first arg does not start with '-' and contains option letters */
  if(av[1][0] != '-') {
    const char* p = av[1];
    int n = 0;
    /* count new argc: each letter -> one arg, plus args for f/C/I (these take args) */
    while(*p) {
      if(*p == 'f' || *p == 'C' || *p == 'I')
        n += 2; /* option + its argument */
      else
        n += 1; /* flag only (c, x, t, v, z, j, J, Z, a, 0) */
      p++;
    }
    n += *argc - 2; /* remaining original args */
    char** nv = alloc((n + 1) * sizeof(char*));
    int ni = 0;
    nv[ni++] = av[0]; /* command name */

    p = av[1];
    int ai = 2; /* index in original argv for option arguments */
    while(*p) {
      char ch = *p++;
      if(ch == 'f' || ch == 'C' || ch == 'I') {
        if(ai >= *argc) {
          alloc_free(nv);
          return -1; /* missing argument */
        }
        nv[ni++] = (ch == 'C') ? "-C" : (ch == 'I' ? "-I" : "-f");
        nv[ni++] = av[ai++];
      } else {
        char* opt = alloc(3);
        opt[0] = '-';
        opt[1] = ch;
        opt[2] = '\0';
        nv[ni++] = opt;
      }
    }
    /* copy remaining args */
    while(ai < *argc)
      nv[ni++] = av[ai++];
    nv[ni] = NULL;

    struct tar_ctx* ctx = ctxv;
    ctx->in.argv_own = nv;
    *argv = nv;
    *argc = ni;
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* filter_ops table */

const struct filter_ops tar_ops = {
    .opts = "cxtruAdvlwC:f:0T:X:zjJZaI:kUpmOH:hPSN:Q:R:W:y:b:V:",
    .longopts =
        /* operation */
    "create=c extract=x list=t append=r update=u delete=D catenate=A "
    "concatenate=A diff=d compare=d difference=d "
    /* archive and name lists */
    "file=f directory=C files-from:=T exclude-from:=X null=0 format:=H "
    "blocking-factor:=b label:=V "
    /* selection */
    "exclude:=\006 exclude-vcs=\016 exclude-backups=\017 wildcards=\007 "
    "no-wildcards=\010 anchored=\011 no-anchored=\012 "
    "wildcards-match-slash=\013 no-wildcards-match-slash=\014 "
    "recursion=\015 no-recursion=\020 newer:=N after-date:=N "
    "newer-mtime:=\033 occurrence?=F strip-components:=\021 transform:=Y "
    "xform:=Y show-transformed-names=e "
    /* extraction */
    "keep-old-files=k skip-old-files=\022 keep-newer-files=\023 "
    "overwrite=\024 unlink-first=U same-permissions=p "
    "preserve-permissions=p no-same-permissions=\025 same-owner=\026 "
    "no-same-owner=\027 numeric-owner=\030 touch=m to-stdout=O "
    /* creation */
    "dereference=h hard-dereference=\034 absolute-names=P "
    "one-file-system=\035 sparse=S owner:=Q group:=R mode:=W mtime:=y "
    "remove-files=\037 totals=\036 ignore-failed-read=\032 xattrs=\031 "
    "acls=\031 selinux=\031 "
    /* compression */
    "gzip=z gunzip=z ungzip=z bzip2=j xz=J compress=Z uncompress=Z "
    "auto-compress=a use-compress-program:=I lzma=\001 lzip=\002 "
    "lzop=\003 lz4=\004 zstd=\005 "
    /* output, and options that are accepted without effect */
    "verbose=v utc=E warning:=K quoting-style:=G check-links=l "
    "interactive=w confirmation=w ",
    .size = sizeof(struct tar_ctx),
    .prepare = tar_prepare,
    .option = tar_option,
    .setup = tar_setup,
    .err_status = 2,
    .step = tar_step,
    .status = tar_status,
    .finish = tar_finish,
    .each = tar_each,
    .permute = 1,
};

FILTER_BUILTIN(tar)
const struct builtin_filter filter_tar = {&tar_ops};

/* ------------------------------------------------------------------ */
/* the -C bracket (fchdir back to the starting directory) and the user database do not exist on these */
#if defined(ARC_NO_PASSWD)
#define tar_fchdir(fd) 0
#define tar_open_cwd() 0
#define tar_close_cwd(fd) ((void)(fd))
#define tar_euid() 1
#else
#define tar_fchdir(fd) fchdir(fd)
#define tar_open_cwd() open(".", O_RDONLY | O_DIRECTORY)
#define tar_close_cwd(fd) close(fd)
#define tar_euid() geteuid()
#endif

/* helpers */

/* -c, -r: the operands are roots to archive */
static int
tar_adds(const struct tar_ctx* t) {
  return t->mode == 'c' || t->mode == 'r' || t->mode == 'u';
}

/* -r, -u: the archive file is rewritten through a temp file */
static int
tar_rewrites(const struct tar_ctx* t) {
  return t->mode == 'r' || t->mode == 'u' || t->mode == 'D' || t->mode == 'A';
}

/* "tar: " and the parts, one buffer_putm_internal() to stderr (fd 2 as redirected), then the end:
 * the newline, status 2, and the filter's own error mark so filter_run stays quiet */
#define tar_error(t, ...) (buffer_putm_internal(fd_err->w, "tar: ", __VA_ARGS__, (char*)0), tar_error_end(t))

static void
tar_error_end(struct tar_ctx* t) {
  buffer_putnlflush(fd_err->w);

  if(t->status < 2)
    t->status = 2;

  t->in.err_msg = ""; /* an option or setup failure was reported: filter_run stays quiet */
}

/* a -v line (t->lb) goes to the step's unit, or to stderr when stdout carries the archive or the data */
static void
tar_vline(struct tar_ctx* t, int to_unit, const char** unit, size_t* len) {
  if(to_unit) {
    *unit = t->lb.s;
    *len = t->lb.len;
  } else {
    buffer_put(fd_err->w, t->lb.s, t->lb.len);
    buffer_flush(fd_err->w);
  }
}

/* a message that is no failure: the status stays */
static void
tar_warn(struct tar_ctx* t, const char* msg) {
  int st = t->status;

  tar_error(t, msg);
  t->status = st;
}

/* prints what the last arc_ext call reported; a warning leaves the status alone */
static void
tar_ext_report(struct tar_ctx* t) {
  if(t->ext.warn)
    tar_warn(t, t->ext.warn);

  if(t->ext.err)
    tar_error(t, t->ext.nb.s, ": ", t->ext.err);
}

/* the walk of the roots to archive writes to t->io with the options of -c and -r */
static void
tar_add_setup(struct tar_ctx* t) {
  arc_add_init(&t->add, &t->io, &t->sel);
  t->add.ov = t->ov;
  t->add.xf = &t->xf;
  t->add.remove = t->remove;
  t->add.deref = t->deref;
  t->add.one_fs = t->one_fs;
  t->add.absolute = t->absolute;
  t->add.no_recurse = t->no_recurse;
  t->add.hard_deref = t->hard_deref;
}

static int
tar_open_archive(struct tar_ctx* t) {
  if(tar_rewrites(t)) {
    int bs = (t->bfactor ? t->bfactor : 20) * 512;

    if(arc_rewrite_open(&t->rw, &t->io, t->archive_path, bs) != 0) {
      tar_error(t, t->rw.err);
      arc_rewrite_abort(&t->rw);
      return -1;
    }

    if(t->mode == 'u' && arc_idx_load(&t->idx, t->archive_path) != 0) {
      tar_error(t, t->archive_path, ": Cannot read the archive");
      arc_rewrite_abort(&t->rw);
      return -1;
    }

    t->rewriting = 1;
    t->ar = t->io.ar;
    tar_add_setup(t);

    if(t->mode == 'u')
      t->add.newer_than = &t->idx;

    return 0;
  }

  if(t->mode == 'c') {
    /* -f FILE writes its fd, otherwise the blocks are the unit of each step (stdout, a chain) */
    if(arc_io_new_write(&t->io) != 0) {
      tar_error(t, "archive_write_new failed");
      return -1;
    }

    {
      const char* cn = t->autoc && t->archive_path ? arc_filter_ext(t->archive_path) : t->comp;

      { /* GNU's record: 20 blocks of 512 bytes unless -b says otherwise */
        int bs = (t->bfactor ? t->bfactor : 20) * 512;

        archive_write_set_bytes_per_block(t->io.ar, bs);
        archive_write_set_bytes_in_last_block(t->io.ar, bs);
      }

      if(arc_format_by_name(&t->io, t->format) != 0) {
        tar_error(t, t->format, ": Invalid archive format");
        arc_io_close(&t->io);
        return -1;
      }

      if((t->prog ? arc_filter_by_program(&t->io, t->prog)
          : cn    ? arc_filter_by_name(&t->io, cn)
                  : 0) != 0 ||
         arc_io_open_write(&t->io, t->afd > 0 ? t->afd : -1) != 0) {
        tar_error(t, archive_error_string(t->io.ar));
        arc_io_close(&t->io);
        return -1;
      }
    }

    t->ar = t->io.ar;
    tar_add_setup(t);
    return 0;
  } else {
    /* -f FILE reads its fd, otherwise the archive is the filter input (stdin, a chain) */
    if(arc_io_open_read(&t->io, t->afd > 0 ? NULL : &t->in, t->afd) != 0) {
      tar_error(t, "open archive failed: ", (t->io.ar ? archive_error_string(t->io.ar) : "out of memory"));
      arc_io_close(&t->io);
      return -1;
    }

    t->ar = t->io.ar;
    return 0;
  }

  return 0;
}

static void
tar_close_archive(struct tar_ctx* t) {
  if(t->add.links)
    archive_entry_linkresolver_free(t->add.links);

  t->add.links = NULL;

  if(t->list_fd > 0)
    close(t->list_fd);

  t->list_fd = 0;
  arc_add_free(&t->add);
  arc_ext_free(&t->ext);
  arc_rewrite_abort(&t->rw);
  arc_idx_free(&t->idx);
  arc_xform_free(&t->xf);
  arc_io_close(&t->io);
  t->ar = NULL;

  if(t->archive_path && t->afd > 0) {
    close(t->afd);
    t->afd = 0;
  }
}

/* --delete: an entry stays unless an operand selects it */
static int
tar_keep(void* ctx, struct archive_entry* e) {
  struct tar_ctx* t = ctx;

  return !t->sel_init || arc_sel_match(&t->sel, archive_entry_pathname(e)) <= 0;
}

/* -d: "NAME: what differs" on stdout, status 1 */
static void
tar_dmsg(struct tar_ctx* t, const char* name, const char* msg) {
  stralloc_cats(&t->lb, name);
  stralloc_cats(&t->lb, ": ");
  stralloc_cats(&t->lb, msg);
  stralloc_catc(&t->lb, '\n');

  if(t->status < 1)
    t->status = 1;
}

/* -d: compares one member with the file system below -C. the data is read in blocks */
static void
tar_diff(struct tar_ctx* t, struct archive_entry* e, const char** unit, size_t* len) {
  const char* name = archive_entry_pathname(e);
  struct stat st;
  int type = (int)archive_entry_filetype(e);

  t->lb.len = 0;
  t->pb.len = 0;

  if(t->ncwd > 0) {
    stralloc_cats(&t->pb, t->cwdv[t->ncwd - 1].dir);
    stralloc_catc(&t->pb, '/');
  }

  stralloc_cats(&t->pb, name);
  stralloc_nul(&t->pb);

  if(lstat(t->pb.s, &st) != 0) {
    int st0 = t->status;

    tar_error(t, name, ": Warning: Cannot stat: ", strerror(errno));
    t->status = st0 < 1 ? 1 : st0;
    archive_read_data_skip(t->ar);
    return;
  }

  if((unsigned)type != (st.st_mode & S_IFMT)) {
    tar_dmsg(t, name, "File type differs");
    archive_read_data_skip(t->ar);
    goto out;
  }

  if(type == AE_IFLNK) {
    char target[4096];
    ssize_t n = readlink(t->pb.s, target, sizeof(target) - 1);
    const char* want = archive_entry_symlink(e);

    if(n < 0 || !want || (size_t)n != str_len(want) || !byte_equal(target, (size_t)n, want))
      tar_dmsg(t, name, "Symlink differs");
  } else {
    if((archive_entry_perm(e) & 07777) != (st.st_mode & 07777))
      tar_dmsg(t, name, "Mode differs");

    if(type != AE_IFDIR && archive_entry_mtime(e) != st.st_mtime) /* a directory's own time moves with its entries */
      tar_dmsg(t, name, "Mod time differs");

    if(type == AE_IFREG) {
      if(archive_entry_size(e) != (int64_t)st.st_size) {
        tar_dmsg(t, name, "Size differs");
      } else if(st.st_size > 0) {
        int fd = open_file(t->pb.s, O_RDONLY, 0);
        char fbuf[16384];
        const void* b;
        size_t n;
        la_int64_t off;
        int differ = 0;

        if(fd < 0) {
          tar_dmsg(t, name, "Cannot open");
        } else {
          while(!differ && archive_read_data_block(t->ar, &b, &n, &off) == ARCHIVE_OK) {
            const char* p = b;

            while(n && !differ) {
              size_t c = n < sizeof(fbuf) ? n : sizeof(fbuf), got = 0;

              while(got < c) {
                ssize_t r = read(fd, fbuf + got, c - got);

                if(r <= 0)
                  break;

                got += (size_t)r;
              }

              if(got != c || !byte_equal(fbuf, c, p))
                differ = 1;

              p += c;
              n -= c;
            }
          }

          close(fd);

          if(differ)
            tar_dmsg(t, name, "Contents differ");
        }
      }
    }
  }

  archive_read_data_skip(t->ar);

out:
  *unit = t->lb.s ? t->lb.s : "";
  *len = t->lb.len;
}

/* -c: one slice of work. the unit is what libarchive wrote meanwhile; it is
 * dead as soon as the next step() runs, which clears it first */
static int
tar_step_create(struct tar_ctx* t, const char** unit, size_t* len) {
  int fdmode = t->afd > 0 || t->rewriting;

  if(t->create_done)
    return 0;

  /* -C paths are relative to the caller's directory: keep an fd to . for
   * the whole step, fchdir back before each root and at the end */
  int base_fd = tar_open_cwd();

  if(base_fd < 0) {
    tar_error(t, strerror(errno));
    return 0;
  }
  arc_io_reset(&t->io);

  do {
    if(!t->walking) {
      const char* path = NULL;
      size_t path_len = 0;

      int listed = 0;

      if(t->listing && (!t->paths || !*t->paths || t->file_idx >= t->list_at)) {
        int r = arc_names_next(&t->names, &path, &path_len);

        if(r < 0) {
          tar_error(t, "name list read error");
          return -1;
        }

        if(r == 0) {
          t->listing = 0;
          path = NULL;
        } else
          listed = 1;
      }

      if(!path && t->paths && *t->paths)
        path = *t->paths++;

      if(!path && !t->nnames && t->mode == 'c') {
        tar_error(t, "Cowardly refusing to create an empty archive");
        t->create_done = 1;
        break;
      }

      if(!path && t->rewriting) { /* the new archive replaces the old one only when nothing failed */
        if(t->status >= 2)
          arc_rewrite_abort(&t->rw);
        else if(arc_rewrite_finish(&t->rw) != 0)
          tar_error(t, t->rw.err);

        t->create_done = 1;
        break;
      }

      if(!path) { /* every root is done: the trailer is the last unit */
        if(arc_io_finish(&t->io) != 0) {
          tar_error(t, archive_error_string(t->io.ar));
        }

        if(t->totals) { /* "Total bytes written: 10240" on stderr, as GNU without the rate */
          char nb[FMT_ULONG + 40];
          size_t n = 0;

          byte_copy(nb, 21, "Total bytes written: ");
          { /* the last record is padded when the writer closes */
            unsigned long long bs = (t->bfactor ? t->bfactor : 20) * 512ull, w = (unsigned long long)archive_filter_bytes(t->io.ar, -1);

            n = 21 + fmt_ulonglong(nb + 21, (w + bs - 1) / bs * bs);
          }
          nb[n++] = '\n';
          buffer_put(fd_err->w, nb, n);
          buffer_flush(fd_err->w);
        }

        t->create_done = 1;
        break;
      }

      /* the last -C entry with at <= file_idx applies to this root */
      if(t->ncwd > 0) {
        int cwd_idx = -1;
        for(int j = 0; j < t->ncwd; j++) {
          if(t->cwdv[j].at <= t->file_idx)
            cwd_idx = j;
        }

        tar_fchdir(base_fd);
        if(cwd_idx >= 0 && chdir(t->cwdv[cwd_idx].dir) != 0) {
          tar_error(t, "cannot chdir to ", t->cwdv[cwd_idx].dir, ": ", strerror(errno));
          t->status = 2;
          t->file_idx++;
          continue;
        }
      }

      if(listed && !t->null_input && (t->list_cd || (path[0] == '-' && path[1] == 'C' && (!path[2] || path[2] == ' ')))) {
        const char* dir = t->list_cd ? path : path[2] ? path + 3 : NULL;

        t->list_cd = !dir;

        if(dir) {
          if(t->list_fd > 0)
            tar_fchdir(t->list_fd);

          if(chdir(dir) != 0)
            tar_error(t, "cannot chdir to ", dir, ": ", strerror(errno));
          else {
            if(t->list_fd > 0)
              close(t->list_fd);

            t->list_fd = tar_open_cwd();
          }
        }

        continue;
      }

      if(t->list_fd > 0)
        tar_fchdir(t->list_fd);

      t->nnames++;

      if(arc_add_path(&t->add, path) != 0) {
        tar_error(t, path, ": Cannot stat: ", (strerror(archive_errno(t->add.da) ? archive_errno(t->add.da) : ENOENT)));
        t->file_idx++;
        continue;
      }

      t->walking = 1;
      t->file_idx += !listed;
    }

    switch(arc_add_step(&t->add, 65536)) {
      case 0: /* root done: back to the base directory */
        tar_fchdir(base_fd);
        t->walking = 0;
        break;
      case -1:
        tar_error(t, t->add.err);
        tar_fchdir(base_fd);
        t->walking = 0;
        break;
      default:
        if(t->add.soft) {
          const char* e = t->add.errnum ? strerror(t->add.errnum) : t->add.err;

          if(t->ignore_fail) { /* a warning: the status stays */
            int st = t->status;

            tar_error(t, (t->add.errname ? t->add.errname : t->add.root), ": Warning: Cannot ", (t->add.errname ? "open" : "stat"), ": ", e);
            t->status = st;
          } else if(t->add.errname)
            tar_error(t, t->add.errname, ": Cannot open: ", e);
          else
            tar_error(t, t->add.root, ": Cannot stat: ", e);
        }

        if(t->add.warn)
          tar_warn(t, t->add.warn);

        if(t->add.last && t->verbose) {
          t->lb.len = 0;
          arc_list_line(&t->lb, t->add.last, ARC_LIST_NAME, NULL);
          tar_vline(t, fdmode, unit, len);
        }

        break;
    }
  } while(!interrupt_poll() && !fdmode && t->io.len < 32768);

  /* the step may end mid-walk (io.len >= 32 KiB): back to the base directory
   * so the next step's open(".") is the caller's directory again */
  tar_fchdir(base_fd);
  tar_close_cwd(base_fd);

  if(!fdmode) {
    *unit = t->io.out;
    *len = t->io.len;
  }

  return 1;
}

/* ------------------------------------------------------------------ */
/* option handler */

/* a --newer DATE: the mtime of the file it names (starts with / or .), else a date string */
static int
tar_date(const char* s, time_t* out) {
  struct stat st;

  if(*s == '/' || *s == '.') {
    if(stat(s, &st) != 0)
      return -1;

    *out = st.st_mtime;
    return 0;
  }

  return date_parse(s, time(NULL), out);
}

static int
tar_option(void* ctxv, int ch) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  switch(ch) {
    case 'c':
    case 'x':
    case 't':
    case 'r':
    case 'u':
    case 'D':
    case 'A':
    case 'd':
      if(t->mode) {
        tar_error(t, "You may not specify more than one `-Acdtrux' or `--test-label' option");
        return -1;
      }

      t->mode = ch;
      break;

    case 'v': t->verbose = 1; break;
    case 'C': {
      if(t->ncwd >= t->cwd_cap) {
        int ncap = t->cwd_cap ? t->cwd_cap * 2 : 4;
        struct tar_cwd* nv = alloc_re(t->cwdv, ncap * sizeof(struct tar_cwd));
        if(!nv) {
          tar_error(t, "out of memory");
          return -1;
        }
        t->cwdv = nv;
        t->cwd_cap = ncap;
      }
      t->cwdv[t->ncwd].dir = shell_optarg;
      t->cwdv[t->ncwd].at = t->in.nseen;
      t->ncwd++;
      break;
    }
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
    case 'T':
      t->name_list_path = shell_optarg;
      t->list_at = t->in.nseen;
      break;
    case 'X': t->excl_list_path = shell_optarg; break;
    case '\020': t->no_recurse = 1; break;
    case 'k':
      t->keep = 1;
      t->xflags = (t->xflags & ~ARCHIVE_EXTRACT_NO_OVERWRITE_NEWER) | ARCHIVE_EXTRACT_NO_OVERWRITE;
      break;
    case '\022':
      t->keep = 0;
      t->xflags = (t->xflags & ~ARCHIVE_EXTRACT_NO_OVERWRITE_NEWER) | ARCHIVE_EXTRACT_NO_OVERWRITE;
      break;
    case '\023':
      t->keep = 0;
      t->xflags = (t->xflags & ~ARCHIVE_EXTRACT_NO_OVERWRITE) | ARCHIVE_EXTRACT_NO_OVERWRITE_NEWER;
      break;
    case '\024':
      t->keep = 0;
      t->xflags &= ~(ARCHIVE_EXTRACT_NO_OVERWRITE | ARCHIVE_EXTRACT_NO_OVERWRITE_NEWER);
      break;
    case 'U': t->xflags |= ARCHIVE_EXTRACT_UNLINK; break;
    case 'p': t->xset |= ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_ACL | ARCHIVE_EXTRACT_XATTR | ARCHIVE_EXTRACT_FFLAGS; break;
    case '\025':
      t->xclr |= ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_ACL | ARCHIVE_EXTRACT_XATTR | ARCHIVE_EXTRACT_FFLAGS;
      t->xset &= ~ARCHIVE_EXTRACT_PERM;
      break;
    case '\026':
      t->xset |= ARCHIVE_EXTRACT_OWNER;
      t->xclr &= ~ARCHIVE_EXTRACT_OWNER;
      break;
    case '\027':
      t->xclr |= ARCHIVE_EXTRACT_OWNER;
      t->xset &= ~ARCHIVE_EXTRACT_OWNER;
      break;
    case '\030':
      t->xset |= ARC_EXT_NUMERIC;
      t->ov.numeric = 1;
      break;
    case 'm': t->xclr |= ARCHIVE_EXTRACT_TIME; break;
    case 'O': t->to_stdout = 1; break;
    case 'H': t->format = shell_optarg; break;
    case 'h': t->deref = 1; break;
    case 'e':
    case 'K':
    case 'G':
    case 'l': break; /* --warning, --quoting-style, --check-links: accepted, no effect */
    case 'E': t->utc = 1; break;
    case 'Y': {
      const char* err;

      if(arc_xform_add(&t->xf, shell_optarg, &err) != 0) {
        tar_error(t, shell_optarg, ": ", err);
        return -1;
      }

      break;
    }
    case 'F': {
      unsigned u = 1;
      size_t n = shell_optarg ? scan_uint(shell_optarg, &u) : 0;

      if(shell_optarg && (!n || shell_optarg[n] || !u)) {
        tar_error(t, shell_optarg, ": Invalid number for --occurrence");
        return -1;
      }

      t->occur = (int)u;
      break;
    }
    case 'w': tar_error(t, "--interactive: not supported"); return -1;
    case 'V': break; /* the label is accepted; the writers have no place for it */
    case '\036': t->totals = 1; break;
    case '\037': t->remove = 1; break;
    case '\032': t->ignore_fail = 1; break;
    case 'b': {
      unsigned u = 0;
      size_t n = scan_uint(shell_optarg, &u);

      if(!n || shell_optarg[n] || !u || u > 128) {
        tar_error(t, shell_optarg, ": Invalid blocking factor");
        return -1;
      }

      t->bfactor = (int)u;
      break;
    }
    case 'Q':
    case 'R': {
      unsigned u = 0;
      size_t n = scan_uint(shell_optarg, &u);
      int is_uid = ch == 'Q';

      if(n && !shell_optarg[n]) {
        if(is_uid)
          t->ov.uid = u, t->ov.set_uid = 1;
        else
          t->ov.gid = u, t->ov.set_gid = 1;
#ifdef ARC_NO_PASSWD
      } else if(1) {
        tar_error(t, shell_optarg, ": Invalid ", (is_uid ? "owner" : "group"), " (only numbers here)");
        return -1;
#else
      } else if(is_uid) {
        struct passwd* pw = getpwnam(shell_optarg);

        if(!pw) {
          tar_error(t, shell_optarg, ": Invalid owner");
          return -1;
        }
        t->ov.uid = pw->pw_uid, t->ov.set_uid = 1, t->ov.uname = shell_optarg;
      } else {
        struct group* gr = getgrnam(shell_optarg);

        if(!gr) {
          tar_error(t, shell_optarg, ": Invalid group");
          return -1;
        }
        t->ov.gid = gr->gr_gid, t->ov.set_gid = 1, t->ov.gname = shell_optarg;
#endif
      }

      break;
    }
    case 'W': {
      unsigned m = 0;

      if(arc_mode_apply(shell_optarg, &m, 0) != 0) {
        tar_error(t, shell_optarg, ": Invalid mode given");
        return -1;
      }

      t->ov.mode = shell_optarg;
      break;
    }
    case 'y':
      if(tar_date(shell_optarg, &t->ov.mtime) != 0) {
        tar_error(t, shell_optarg, ": Invalid date format");
        return -1;
      }

      t->ov.set_mtime = 1;
      break;
    case 'P': t->absolute = 1; break;
    case '\035': t->one_fs = 1; break;
    case '\034': t->hard_deref = 1; break;
    case 'S': break; /* sparse files are kept sparse */
    case 'N':
    case '\033': {
      time_t when;

      if(tar_date(shell_optarg, &when) != 0) {
        tar_error(t, shell_optarg, ": Invalid date format");
        return -1;
      }

      if(!t->sel_init) {
        arc_sel_init(&t->sel);
        t->sel_init = 1;
      }
      t->sel.newer = when;
      t->sel.has_newer = 1;
      t->sel.newer_mtime = ch == '\033';
      break;
    }
    case '\031': t->pax_attrs = 1; break;
    case '\021': {
      unsigned u = 0;
      size_t n = scan_uint(shell_optarg, &u);

      if(!n || shell_optarg[n] || u > 65535) {
        tar_error(t, shell_optarg, ": Invalid number for --strip-components");
        return -1;
      }

      t->strip = (int)u;
      break;
    }

    case '\006': /* --exclude */
      if(!t->sel_init) {
        arc_sel_init(&t->sel);
        t->sel_init = 1;
      }
      if(arc_sel_add(&t->sel, shell_optarg, 1, t->exc_flags) != 0)
        return -1;
      break;
    case '\007': /* --wildcards */
      t->inc_flags |= ARC_SEL_WILD;
      t->exc_flags |= ARC_SEL_WILD;
      break;
    case '\010': /* --no-wildcards */
      t->inc_flags &= ~ARC_SEL_WILD;
      t->exc_flags &= ~ARC_SEL_WILD;
      break;
    case '\011': /* --anchored */
      t->inc_flags |= ARC_SEL_ANCHORED;
      t->exc_flags |= ARC_SEL_ANCHORED;
      break;
    case '\012': /* --no-anchored */
      t->inc_flags &= ~ARC_SEL_ANCHORED;
      t->exc_flags &= ~ARC_SEL_ANCHORED;
      break;
    case '\013': /* --wildcards-match-slash */
      t->inc_flags |= ARC_SEL_SLASH;
      t->exc_flags |= ARC_SEL_SLASH;
      break;
    case '\014': /* --no-wildcards-match-slash */
      t->inc_flags &= ~ARC_SEL_SLASH;
      t->exc_flags &= ~ARC_SEL_SLASH;
      break;
    case '\015': /* --recursion */ t->no_recurse = 0; break;
    case '\016': { /* --exclude-vcs */
      static const char* vcs[] = {".git", ".svn", ".hg", ".bzr", "CVS", ".gitignore", ".gitattributes", ".cvsignore"};
      if(!t->sel_init) {
        arc_sel_init(&t->sel);
        t->sel_init = 1;
      }
      for(size_t i = 0; i < sizeof(vcs) / sizeof(vcs[0]); i++)
        if(arc_sel_add(&t->sel, vcs[i], 1, 0) != 0)
          return -1;
      break;
    }
    case '\017': { /* --exclude-backups */
      if(!t->sel_init) {
        arc_sel_init(&t->sel);
        t->sel_init = 1;
      }
      if(arc_sel_add(&t->sel, "*~", 1, ARC_SEL_WILD) != 0 || arc_sel_add(&t->sel, ".#*", 1, ARC_SEL_WILD) != 0)
        return -1;
      break;
    }

    case 'z':
    case 'j':
    case 'J':
    case 'Z':
    case 'a':
    case 'I':
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
      if(t->comp || t->prog || t->autoc) {
        tar_error(t, "You may not specify more than one `-Ijzz' option");
        return -1;
      }

      if(ch == 'a')
        t->autoc = 1;
      else if(ch == 'I')
        t->prog = shell_optarg;
      else
        t->comp = ch == 'z'   ? "gzip"
                  : ch == 'j' ? "bzip2"
                  : ch == 'J' ? "xz"
                  : ch == 'Z' ? "compress"
                  : ch == 1   ? "lzma"
                  : ch == 2   ? "lzip"
                  : ch == 3   ? "lzop"
                  : ch == 4   ? "lz4"
                              : "zstd";

      break;
    default: tar_error(t, "usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]"); return -1;
  }

  return 0;
}

/* ------------------------------------------------------------------ */
/* each: called once per non-option operand (member names for -x/-t) */

static int
tar_each(void* ctxv, const char* src) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;

  if(src) {
    if(!t->sel_init) {
      arc_sel_init(&t->sel);
      t->sel_init = 1;
    }
    if(arc_sel_add(&t->sel, src, 0, t->inc_flags) != 0) {
      tar_error(t, "out of memory");
      return -1;
    }
  }

  return 0;
}

/* reads the list at path into the selection: includes (excl 0) or excludes (excl 1).
 * "-" is refused: only -c reads its -T list from the filter input */
static int
tar_list_patterns(struct tar_ctx* t, const char* path, int excl) {
  struct arc_names n;
  const char* p;
  size_t len;
  int r;

  if(str_equal(path, "-") && !t->archive_path) { /* stdin is the archive */
    tar_error(t, "Options '-T -' and '-f -' both read stdin");
    return -1;
  }

  if(arc_names_open(&n, &t->in, path, t->null_input) != 0) {
    tar_error(t, path, ": Cannot open: ", strerror(errno));
    return -1;
  }

  if(!t->sel_init) {
    arc_sel_init(&t->sel);
    t->sel_init = 1;
  }

  while((r = arc_names_next(&n, &p, &len)) > 0)
    if(arc_sel_add(&t->sel, p, excl, excl ? t->exc_flags : t->inc_flags) != 0) {
      r = -2;
      break;
    }

  arc_names_close(&n);

  if(r < 0) {
    {
      if(r == -2)
        tar_error(t, "out of memory");
      else
        tar_error(t, path, ": read error");
    }
    return -1;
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
    tar_error(t, "usage: tar [-c|-x|-t] [-v] [-C dir] -f file [member...]");
    return -1;
  }

  t->paths = t->in.files;

  if(t->pax_attrs) { /* extended attributes need the pax format */
    if(t->format && !str_equal(t->format, "pax") && !str_equal(t->format, "posix")) {
      tar_error(t, "--xattrs, --acls and --selinux are not supported for the ", t->format, " format");
      return -1;
    }

    t->format = "pax";
  }
  /* GNU: root keeps permissions and ownership by default, others get the mode under their umask */
  t->xflags |= ARCHIVE_EXTRACT_TIME | (tar_euid() == 0 ? ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_OWNER : 0);
  t->xflags = (t->xflags | t->xset) & ~t->xclr;

  /* GNU defaults: an include pattern has no wildcards, an exclude has
   * wildcards on and both match /; the --wildcards family toggles */
  t->inc_flags = ARC_SEL_SLASH;
  t->exc_flags = ARC_SEL_WILD | ARC_SEL_SLASH;

  if(!tar_adds(t) && t->mode != 'A' && t->paths) { /* -x/-t: the operands name members */
    for(; *t->paths; t->paths++)
      if(tar_each(t, *t->paths) != 0)
        return -1;

    t->paths = NULL;
  }

  if(!tar_adds(t) && t->name_list_path && tar_list_patterns(t, t->name_list_path, 0) != 0)
    return -1;

  if(t->excl_list_path && tar_list_patterns(t, t->excl_list_path, 1) != 0)
    return -1;

  /* -c: open the name list reader when operands are not given (-T or stdin) */
  if(tar_adds(t) && (!t->paths || t->name_list_path)) {
    t->listing = 1;

    if(arc_names_open(&t->names, &t->in, t->name_list_path, t->null_input) != 0) {
      tar_error(t, (t->name_list_path ? t->name_list_path : "-"), ": Cannot open name list");
      return -1;
    }
  }

  /* -f file: opened before -C, as GNU tar does: a relative name is relative to the caller's directory */
  if(tar_rewrites(t) && (t->comp || t->prog || t->autoc)) {
    tar_error(t, "Cannot update compressed archives");
    return -1;
  }

  if(tar_rewrites(t) && !t->archive_path) {
    tar_error(t, "Options '-Aru' are incompatible with '-f -'");
    return -1;
  }

  if(t->archive_path && !tar_rewrites(t)) {
    int fl = t->mode == 'c' ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY;

    if((t->afd = open_file(t->archive_path, fl, 0666)) < 0) {
      tar_error(t, t->archive_path, ": ", strerror(errno));
      t->afd = 0;
      return -1;
    }
  }

  if(t->ncwd > 0) {
    /* -x/-t: -C applies to the member names, not to the process.
       The archive may be produced lazily by an upstream stage that still
       has to open files in the old cwd. Use the last -C for all members. */
    const char* cwd = t->cwdv[t->ncwd - 1].dir;
    struct stat st;
    int e = stat(cwd, &st) != 0 ? errno : S_ISDIR(st.st_mode) ? 0 : ENOTDIR;

    if(e) {
      tar_error(t, "cannot chdir to ", cwd, ": ", strerror(e));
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
      if(!t->status)
        t->status = 1;
      t->finished = 1;
      return 0;
    }
  }

  if(t->mode == 'A') { /* -A: the entries of every operand archive follow the old ones */
    if(t->finished)
      return 0;

    if(!t->rw.done) {
      if(arc_rewrite_step(&t->rw, NULL, NULL) < 0) {
        tar_error(t, t->rw.err);
        t->finished = 1;
        return 0;
      }

      return 1;
    }

    if(t->paths && *t->paths) {
      if(arc_rewrite_next(&t->rw, *t->paths) != 0)
        tar_error(t, *t->paths, ": ", t->rw.err);

      t->paths++;
      return 1;
    }

    if(t->status >= 2)
      arc_rewrite_abort(&t->rw);
    else if(arc_rewrite_finish(&t->rw) != 0)
      tar_error(t, t->rw.err);

    t->finished = 1;
    return 0;
  }

  if(t->mode == 'D') { /* --delete: the old entries minus the selected ones */
    if(t->finished)
      return 0;

    if(!t->rw.done) {
      if(arc_rewrite_step(&t->rw, tar_keep, t) < 0) {
        tar_error(t, t->rw.err);
        t->finished = 1;
        return 0;
      }

      return 1;
    }

    if(t->sel_init) {
      size_t um = 0;
      const char* unmatched;

      while((unmatched = arc_sel_unmatched(&t->sel, &um)) != NULL)
        tar_error(t, unmatched, ": Not found in archive");
    }

    if(t->status >= 2)
      arc_rewrite_abort(&t->rw);
    else if(arc_rewrite_finish(&t->rw) != 0)
      tar_error(t, t->rw.err);

    t->finished = 1;
    return 0;
  }

  if(tar_rewrites(t) && !t->rw.done) { /* the old entries first */
    if(arc_rewrite_step(&t->rw, NULL, NULL) < 0) {
      tar_error(t, t->rw.err);
      t->finished = 1;
      return 0;
    }

    return 1;
  }

  if(tar_adds(t))
    return tar_step_create(t, unit, len);

  if(t->mode == 'x') {
    struct archive_entry* entry;
    int r, match = 0;
    const char* name;

    /* extract mode */
    if(t->finished)
      return 0;

    if(!t->ext.dw && arc_ext_init(&t->ext, t->ar, t->ncwd > 0 ? t->cwdv[t->ncwd - 1].dir : NULL, t->xflags) != 0) {
      tar_error(t, "out of memory");
      return -1;
    }

    t->ext.keep = t->keep;
    t->ext.xf = &t->xf;
    t->ext.strip = t->strip;
    t->ext.absolute = t->absolute;
    t->ext.to_unit = t->to_stdout;

    if(t->ext.open) { /* the data of the member, one block */
      arc_ext_data(&t->ext);
      tar_ext_report(t);

      if(!t->ext.open && t->occ_done)
        t->finished = 1;
      *unit = t->ext.ulen ? (const char*)t->ext.ubuf : "";
      *len = t->ext.ulen;
      return 1;
    }

    if((r = archive_read_next_header(t->ar, &entry)) == ARCHIVE_EOF) {
      if(!t->nent && archive_filter_bytes(t->ar, -1) == 0) {
        tar_error(t, "empty archive file");
        t->status = 2;
      }

      if(t->sel_init) {
        size_t um = 0;
        const char* unmatched;
        while((unmatched = arc_sel_unmatched(&t->sel, &um)) != NULL) {
          tar_error(t, unmatched, ": Not found in archive");
          t->status = 2;
        }
      }

      t->finished = 1;
      return 0;
    }

    t->nent++;

    if(r != ARCHIVE_OK) {
      tar_error(t, "read header failed: ", archive_error_string(t->ar));
      t->finished = 1;
      return 0;
    }

    if(!(name = archive_entry_pathname(entry)))
      return 1;

    match = t->sel_init ? arc_sel_match(&t->sel, name) > 0 : 1;

    if(match && t->occur && ++t->nseen != t->occur)
      match = 0; /* --occurrence=N: the Nth member of that name only */
    else if(match && t->occur)
      t->occ_done = 1;

    if(match) {
      if(!arc_ext_begin(&t->ext, entry))
        archive_read_data_skip(t->ar);

      tar_ext_report(t);

      if(t->verbose && t->ext.open) {
        t->lb.len = 0;
        stralloc_cats(&t->lb, t->ext.nb.s);
        stralloc_catc(&t->lb, '\n');
        tar_vline(t, !t->to_stdout, unit, len);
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
        tar_error(t, "empty archive file");
        t->status = 2;
      }

      if(t->sel_init) {
        size_t um = 0;
        const char* unmatched;
        while((unmatched = arc_sel_unmatched(&t->sel, &um)) != NULL) {
          tar_error(t, unmatched, ": Not found in archive");
          t->status = 2;
        }
      }

      t->finished = 1;
      return 0;
    }

    t->nent++;

    if(r != ARCHIVE_OK) {
      tar_error(t, "read header failed: ", archive_error_string(t->ar));
      t->finished = 1;
      return 0;
    }

    if(!(name = archive_entry_pathname(entry)))
      return 1;

    match = t->sel_init ? arc_sel_match(&t->sel, name) > 0 : 1;

    if(match && t->mode == 'd') {
      tar_diff(t, entry, unit, len);
      return 1;
    }

    if(match) {
      t->lb.len = 0;
      if(arc_list_line(&t->lb, entry, (t->verbose ? ARC_LIST_GNU_TV : ARC_LIST_NAME) | (t->utc ? ARC_LIST_UTC : 0), &t->ugw) != 0) {
        tar_error(t, "out of memory");
        return -1;
      }
      *unit = t->lb.s;
      *len = t->lb.len;
      return 1;
    }

    archive_read_data_skip(t->ar);
    return 1; /* continue to next entry */
  }

  return 0;
}

/* ------------------------------------------------------------------ */

static void
tar_finish(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;

  if(t->status == 2 && t->opened) /* GNU: once, after the last error */
    tar_error(t, "Exiting with failure status due to previous errors");

  tar_close_archive(t);
  arc_names_close(&t->names);
  stralloc_free(&t->lb);
  stralloc_free(&t->pb);
  filter_in_close(&t->in);

  /* t->cwdv entries point into shell_optarg (argv), do not free individual dirs */
  if(t->cwdv) {
    alloc_free(t->cwdv);
    t->cwdv = NULL;
  }

  if(t->sel_init)
    arc_sel_free(&t->sel);
}

static int
tar_status(void* ctxv) {
  struct tar_ctx* t = (struct tar_ctx*)ctxv;
  return t->status;
}

/* help text used by the builtin table */

const char help_tar[] = "    Create, extract, list and update tar archives (libarchive, GNU tar 1.35 behaviour).\n"
                        "\n"
                        "    Main operation (one of):\n"
                        "      -c  --create                     create an archive\n"
                        "      -x  --extract                    extract members\n"
                        "      -t  --list                       list members\n"
                        "      -r  --append                     append files to the end\n"
                        "      -u  --update                     append files newer than the archived copy\n"
                        "      -d  --diff --compare --difference  compare members with the file system\n"
                        "      -A  --catenate --concatenate     append the members of other archives\n"
                        "          --delete                     delete members from the archive\n"
                        "\n"
                        "    Files and names:\n"
                        "      -f file                          archive ('-' for stdio)\n"
                        "      -C dir  --directory=dir          change directory for the operands that follow\n"
                        "      -T file --files-from=file        read names from file ('-' with -c: the input)\n"
                        "      -0  --null                       names are NUL separated\n"
                        "      -X file --exclude-from=file      read exclude patterns from file\n"
                        "          --exclude=pat                exclude names matching pat\n"
                        "          --exclude-vcs                exclude version control directories\n"
                        "          --exclude-backups            exclude backup and lock files\n"
                        "          --wildcards --no-wildcards   patterns are wildcards or literal\n"
                        "          --anchored --no-anchored     patterns match from the start or anywhere\n"
                        "          --wildcards-match-slash --no-wildcards-match-slash  '*' matches '/' or not\n"
                        "          --recursion --no-recursion   descend into directories (default) or not\n"
                        "      -h  --dereference                follow symlinks\n"
                        "          --hard-dereference           store a hard link as a file of its own\n"
                        "          --one-file-system            stay on one file system\n"
                        "      -P  --absolute-names             keep a leading / and ../\n"
                        "          --transform=s/re/repl/[gixN] rewrite member names (create and extract)\n"
                        "          --xform=...                  same as --transform\n"
                        "          --show-transformed-names     show names after the rewrite\n"
                        "      -N date --newer=date             only files newer than a date or ./file\n"
                        "          --after-date --newer-mtime   same as --newer\n"
                        "          --strip-components=N         drop N leading name components on extraction\n"
                        "\n"
                        "    Archive format:\n"
                        "      -H fmt  --format=fmt             v7 ustar oldgnu gnu pax posix (default gnu)\n"
                        "          --xattrs --acls --selinux    store extra attributes (force pax)\n"
                        "      -b N    --blocking-factor=N      record of N 512-byte blocks (default 20)\n"
                        "      -V label --label=label           accepted\n"
                        "\n"
                        "    Compression:\n"
                        "      -z --gzip --gunzip --ungzip      gzip\n"
                        "      -j --bzip2   -J --xz   -Z --compress --uncompress\n"
                        "         --lzma --lzip --lzop --lz4 --zstd\n"
                        "      -a  --auto-compress              codec from the suffix of -f\n"
                        "      -I prog --use-compress-program=prog   external filter (reading detects it)\n"
                        "\n"
                        "    Override on create:\n"
                        "          --owner=name|N --group=name|N --numeric-owner\n"
                        "          --mode=changes --mtime=date|@N\n"
                        "          --remove-files               delete what was archived\n"
                        "          --totals                     byte count on stderr\n"
                        "          --ignore-failed-read         warn only\n"
                        "\n"
                        "    Extraction:\n"
                        "      -k  --keep-old-files             do not replace existing files (error)\n"
                        "          --skip-old-files             do not replace existing files (silent)\n"
                        "          --keep-newer-files           replace only older files\n"
                        "          --overwrite                  replace existing files (default)\n"
                        "      -U  --unlink-first               remove a file before extracting over it\n"
                        "      -p  --same-permissions           keep permissions (--preserve-permissions)\n"
                        "          --no-same-permissions        apply the umask\n"
                        "          --same-owner --no-same-owner restore the owner or not\n"
                        "      -m  --touch                      do not restore modification times\n"
                        "      -O  --to-stdout                  write the data of the members to stdout\n"
                        "          --occurrence[=N]             only the Nth match of each name\n"
                        "\n"
                        "    Output:\n"
                        "      -v  --verbose                    list names (-tv: GNU long line)\n"
                        "          --utc                        times of -tv in UTC\n"
                        "      -l --check-links  -S --sparse  --warning=name  --quoting-style=style\n"
                        "                                       accepted, no effect\n"
                        "      -w  --interactive --confirmation  not supported (status 2)\n"
                        "\n"
                        "    Not implemented (documented omissions): multi-volume (-M -L),\n"
                        "    -g --listed-incremental, --to-command, --checkpoint*, --rsh-command and\n"
                        "    host:file archives, -W --verify, --sparse-version, --index-file,\n"
                        "    --atime-preserve.\n"
                        "\n"
                        "    Exit status: 0 ok, 1 differences or changed files, 2 fatal.\n"
                        "\n"
                        "    Examples:\n"
                        "      tar -cf archive.tar dir/\n"
                        "      tar -xf archive.tar.gz --strip-components=1\n"
                        "      find . -print0 | tar -c0f archive.tar\n";
