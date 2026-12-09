#include "builtin_config.h"

#if BUILTIN_LS

#include "../../../lib/byte.h"
#include "../../../lib/str.h"
#include "../../../lib/path.h"
#include "../../../lib/uint64.h"
#include "../../../lib/shell.h"
#include "../../../lib/alloc.h"
#include "../../../lib/arena.h"
#include "../../../lib/dirlist.h"
#include "../../../lib/fmt.h"
#include "../../../lib/scan.h"
#include "../../../lib/unix.h"
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../var.h"
#include "config.h"
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

#if defined(HAVE_GETPWUID_R) || defined(HAVE_GETPWUID)
#include <pwd.h>
#endif
#if defined(HAVE_GETGRGID_R) || defined(HAVE_GETGRGID)
#include <grp.h>
#endif

#if WINDOWS_NATIVE
#define ST_BLOCKS(st) 0
#else
#define ST_BLOCKS(st) ((st)->st_blocks)
#endif

/* what the -a/-A/-R/... flags asked for */
struct ls_opts {
  unsigned all : 1;      /* -a: include ".", ".." and dotfiles */
  unsigned almost : 1;   /* -A: dotfiles but not "." and ".." */
  unsigned dirs : 1;     /* -d */
  unsigned unsorted : 1; /* -f */
  unsigned long_fmt : 1; /* -l */
  unsigned recurse : 1;  /* -R */
  unsigned reverse : 1;  /* -r */
  unsigned by_time : 1;  /* -t */
  unsigned by_size : 1;  /* -S */
  unsigned slash : 1;    /* -p */
  unsigned classify : 1; /* -F */
  unsigned inode : 1;    /* -i */
  unsigned numeric : 1;  /* -n: numeric owner and group (implies -l) */
  unsigned noowner : 1;  /* -g: no owner column (implies -l) */
  unsigned nogroup : 1;  /* -o: no group column (implies -l) */
  unsigned quote : 1;    /* -q: unprintable name bytes print as '?' */
  unsigned blocks : 1;   /* -s: size in 1024-byte blocks */
  unsigned use_c : 1;    /* -c: ctime instead of mtime */
  unsigned use_u : 1;    /* -u: atime instead of mtime */
  unsigned comma : 1;    /* -m: stream format, ", " between names */
  unsigned cols : 1;     /* -C: names in columns, filled down; -x: across (across) */
  unsigned across : 1;
  unsigned follow_cmd : 1; /* -H: operand symlinks are followed */
  unsigned follow_all : 1; /* -L: every symlink is followed */
  unsigned color : 1;      /* --color: names in SGR colours */
};

/* one directory entry plus what lstat() said about it (zeroes when no option needs it) */
struct ls_ent {
  char* name;
  char* path;
  struct stat st;
  unsigned dir : 1; /* a directory: what -R descends into */
};

static struct ls_opts ls_o;
<<<<<<< HEAD
=======
static int ls_wlink, ls_wsize;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

/* names, paths, entries: everything of a run; a directory's share is rewound when it is done */
static arena ls_a;

/* the time -t sorts by and -l shows: mtime, or ctime (-c) or atime (-u) */
static time_t
ls_time(const struct stat* st) {
  return ls_o.use_u ? st->st_atime : ls_o.use_c ? st->st_ctime : st->st_mtime;
}

/* name order, or -t newest first, or -S largest first; -r reverses it.
 * Ties fall back to the name, so the order is always total.
 * ----------------------------------------------------------------------- */
static int
ls_cmp(const void* a, const void* b) {
  const struct ls_ent *x = a, *y = b;
  int r = 0;

  if(ls_o.by_size)
    r = x->st.st_size < y->st.st_size ? 1 : x->st.st_size > y->st.st_size ? -1 : 0;
  else if(ls_o.by_time)
    r = ls_time(&x->st) < ls_time(&y->st) ? 1 : ls_time(&x->st) > ls_time(&y->st) ? -1 : 0;

  if(!r)
    r = str_diff(x->name, y->name);

  return ls_o.reverse ? -r : r;
}

/* "-rwxr-xr-x" with s/S (setuid, setgid) and t/T (sticky) where set; the
 * type letter covers dir/char/block/fifo/socket/symlink, '?' for the rest.
 * ----------------------------------------------------------------------- */
static void
ls_put_mode(buffer* b, unsigned int mode) {
  char out[11];
  unsigned int i;
  static const struct {
    unsigned int bit;
    int at;
    char on, off;
  } sp[3] = {{04000, 3, 's', 'S'}, {02000, 6, 's', 'S'}, {01000, 9, 't', 'T'}};

  switch(mode & S_IFMT) {
    case S_IFDIR: out[0] = 'd'; break;
    case S_IFREG: out[0] = '-'; break;
#ifdef S_IFLNK
    case S_IFLNK: out[0] = 'l'; break;
#endif
#ifdef S_IFCHR
    case S_IFCHR: out[0] = 'c'; break;
#endif
#ifdef S_IFBLK
    case S_IFBLK: out[0] = 'b'; break;
#endif
#ifdef S_IFIFO
    case S_IFIFO: out[0] = 'p'; break;
#endif
#ifdef S_IFSOCK
    case S_IFSOCK: out[0] = 's'; break;
#endif
    default: out[0] = '?'; break;
  }

  for(i = 0; i < 9; i++)
    out[1 + i] = (mode & (0400 >> i)) ? "rwxrwxrwx"[i] : '-';

  for(i = 0; i < 3; i++)
    if(mode & sp[i].bit)
      out[sp[i].at] = out[sp[i].at] == 'x' ? sp[i].on : sp[i].off;

  buffer_put(b, out, 10);
}

/* like buffer_putulong0() but for a uint64 -- right-pads with leading
 * spaces to 'pad' columns.
 * ----------------------------------------------------------------------- */
static void
ls_put_size(buffer* b, uint64 size, int pad) {
  char buf[FMT_ULONG];
  ssize_t n = fmt_ulonglong(buf, size);

  if(n < pad)
    buffer_putnspace(b, pad - n);

  buffer_put(b, buf, n);
}

/* prints a user name for 'uid', falling back to the numeric id when
 * no passwd lookup is available or the lookup fails.
 * ----------------------------------------------------------------------- */
static void
ls_put_user(buffer* b, unsigned long uid) {
#if defined(HAVE_GETPWUID_R)
  struct passwd pw, *result = NULL;
  char buf[1024];

  if(getpwuid_r((uid_t)uid, &pw, buf, sizeof(buf), &result) == 0 && result) {
    buffer_puts(b, pw.pw_name);
    return;
  }
#elif defined(HAVE_GETPWUID)
  struct passwd* pw = getpwuid((uid_t)uid);

  if(pw) {
    buffer_puts(b, pw->pw_name);
    return;
  }
#endif
  buffer_putulong(b, uid);
}

/* prints a group name for 'gid', falling back to the numeric id when
 * no group lookup is available or the lookup fails.
 * ----------------------------------------------------------------------- */
static void
ls_put_group(buffer* b, unsigned long gid) {
#if defined(HAVE_GETGRGID_R)
  struct group gr, *result = NULL;
  char buf[1024];

  if(getgrgid_r((gid_t)gid, &gr, buf, sizeof(buf), &result) == 0 && result) {
    buffer_puts(b, gr.gr_name);
    return;
  }
#elif defined(HAVE_GETGRGID)
  struct group* gr = getgrgid((gid_t)gid);

  if(gr) {
    buffer_puts(b, gr->gr_name);
    return;
  }
#endif
  buffer_putulong(b, gid);
}

/* "Mon DD HH:MM" for the last six months, "Mon DD  YYYY" for older (or future) files */
static void
ls_put_time(buffer* b, time_t t) {
  static const char mon[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  time_t now = time(NULL);
  struct tm* tm = localtime(&t);

  if(!tm) {
    buffer_puts(b, "?");
    return;
  }

  buffer_put(b, mon[tm->tm_mon % 12], 3);
  buffer_putspace(b);
  buffer_putulong0(b, tm->tm_mday, 2);
  buffer_putspace(b);

  if(t <= now && now - t < 15778476) {
    buffer_putc(b, '0' + tm->tm_hour / 10);
    buffer_putc(b, '0' + tm->tm_hour % 10);
    buffer_putc(b, ':');
    buffer_putc(b, '0' + tm->tm_min / 10);
    buffer_putc(b, '0' + tm->tm_min % 10);
  } else {
    buffer_putc(b, ' ');
    buffer_putulong(b, tm->tm_year + 1900);
  }
}

/* -F / -p marker after the name, 0 for none */
static char
ls_suffix(unsigned int mode) {
  if(S_ISDIR(mode) && (ls_o.slash || ls_o.classify))
    return '/';

  if(ls_o.classify) {
    if(S_ISREG(mode) && (mode & 0111))
      return '*';
#ifdef S_ISLNK
    if(S_ISLNK(mode))
      return '@';
#endif
    if(S_ISFIFO(mode))
      return '|';
#ifdef S_ISSOCK
    if(S_ISSOCK(mode))
      return '=';
#endif
  }

  return 0;
}

static void
ls_put_suffix(buffer* b, unsigned int mode) {
  char c = ls_suffix(mode);

  if(c)
    buffer_putc(b, c);
}

/* SGR colour of an entry (--color): dirs 94, symlinks 36, executables 33, fifos/sockets 35, devices 93 */
static const char*
ls_color(unsigned int mode) {
  if(S_ISDIR(mode))
    return "94";
  if(S_ISLNK(mode))
    return "36";
  if(S_ISREG(mode))
    return mode & 0111 ? "33" : 0;
  if(S_ISFIFO(mode))
    return "35";
#ifdef S_ISSOCK
  if(S_ISSOCK(mode))
    return "35";
#endif
  return S_ISCHR(mode) || S_ISBLK(mode) ? "93" : 0;
}

/* the name, coloured with --color, unprintable bytes as '?' with -q */
static void
ls_put_name(buffer* b, const char* name, unsigned int mode) {
  const char* code = ls_o.color ? ls_color(mode) : 0;

  if(code) {
    buffer_puts(b, "\033[");
    buffer_puts(b, code);
    buffer_putc(b, 'm');
  }

  for(; *name; name++)
    buffer_putc(b, ls_o.quote && ((unsigned char)*name < 32 || *name == 127) ? '?' : *name);

  if(code)
    buffer_puts(b, "\033[0m");
}

/* prints one entry: [inode ][mode links owner group size date ]name[marker][ -> target].
 * The entry was lstat()ed, so a symlink shows as itself, with its target.
 * ----------------------------------------------------------------------- */
static void
ls_put(const struct ls_ent* e) {
  const struct stat* st = &e->st;

  if(ls_o.inode) {
    buffer_putulong(fd_out->w, (unsigned long)st->st_ino);
    buffer_putspace(fd_out->w);
  }

  if(ls_o.blocks) {
    buffer_putulong(fd_out->w, (unsigned long)(((uint64) ST_BLOCKS(st) + 1) / 2));
    buffer_putspace(fd_out->w);
  }

  if(ls_o.long_fmt) {
    ls_put_mode(fd_out->w, st->st_mode);
    buffer_putspace(fd_out->w);
<<<<<<< HEAD
    buffer_putulong0(fd_out->w, st->st_nlink, 3);
=======
    buffer_putulong0(fd_out->w, st->st_nlink, ls_wlink);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    buffer_putspace(fd_out->w);

    if(!ls_o.noowner) {
      if(ls_o.numeric)
        buffer_putulong(fd_out->w, (unsigned long)st->st_uid);
      else
        ls_put_user(fd_out->w, (unsigned long)st->st_uid);

      buffer_putspace(fd_out->w);
    }

    if(!ls_o.nogroup) {
      if(ls_o.numeric)
        buffer_putulong(fd_out->w, (unsigned long)st->st_gid);
      else
        ls_put_group(fd_out->w, (unsigned long)st->st_gid);

      buffer_putspace(fd_out->w);
    }

<<<<<<< HEAD
    ls_put_size(fd_out->w, (uint64)st->st_size, 6);
=======
    ls_put_size(fd_out->w, (uint64)st->st_size, ls_wsize);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    buffer_putspace(fd_out->w);
    ls_put_time(fd_out->w, ls_time(st));
    buffer_putspace(fd_out->w);
  }

  ls_put_name(fd_out->w, e->name, st->st_mode);

  ls_put_suffix(fd_out->w, st->st_mode);

#ifdef S_ISLNK
  if(ls_o.long_fmt && S_ISLNK(st->st_mode)) {
    char target[4096 + 1];
    ssize_t n = readlink(e->path, target, sizeof(target) - 1);

    if(n > 0) {
      buffer_puts(fd_out->w, " -> ");
      buffer_put(fd_out->w, target, n);
    }
  }
#endif
}

static void
ls_print(const struct ls_ent* e) {
  ls_put(e);
  buffer_putnlflush(fd_out->w);
}

/* characters ls_put() writes for a short-format entry (no -l): [inode ][blocks ]name[marker] */
static size_t
ls_cell_len(const struct ls_ent* e) {
  char buf[FMT_ULONG];
  size_t w = str_len(e->name) + (ls_suffix(e->st.st_mode) ? 1 : 0);

  if(ls_o.inode)
    w += fmt_ulong(buf, (unsigned long)e->st.st_ino) + 1;

  if(ls_o.blocks)
    w += fmt_ulong(buf, (unsigned long)(((uint64)ST_BLOCKS(&e->st) + 1) / 2)) + 1;

  return w;
}

/* column widths of v[0..n) in ncol columns into w[]; returns the line they make: each column its
 * widest entry plus two blanks (none after the last), at least 3. A line has to be shorter than
 * the terminal width, so it never touches the right edge. */
static size_t
ls_widths(const struct ls_ent* v, unsigned int n, unsigned int ncol, unsigned int* w) {
  unsigned int nrow = (n + ncol - 1) / ncol, r, c;
  size_t total = 0;

  byte_zero(w, ncol * sizeof(*w));

  for(r = 0; r < n; r++) {
    size_t len = ls_cell_len(&v[r]);

    c = ls_o.across ? r % ncol : r / nrow;

    if(len > w[c])
      w[c] = (unsigned int)len;
  }

  for(c = 0; c < ncol; c++) {
    size_t t = w[c] + (c + 1 < ncol ? 2 : 0);

    total += t < 3 ? 3 : t;
  }

  return total;
}

/* -C / -x: as many columns as fit in $COLUMNS (80) wide, two blanks between them,
 * each as wide as its longest entry. -C numbers entries down the columns, -x across.
 * ----------------------------------------------------------------------- */
static void
ls_columns(const struct ls_ent* v, unsigned int n) {
  const char* cs = var_value("COLUMNS", NULL);
  unsigned int width = 80, ncol, nrow, r, c, *w;
  size_t len;

  if(cs && *cs && scan_uint(cs, &width) != str_len(cs))
    width = 80;

  if(!n)
    return;

  w = alloc_zero(n * sizeof(*w));

  /* the widest layout that fits; one column always does */
  for(ncol = n; ncol > 1 && ls_widths(v, n, ncol, w) >= width; ncol--)
    ;

  ls_widths(v, n, ncol, w);
  nrow = (n + ncol - 1) / ncol;

  for(r = 0; r < nrow; r++) {
    for(c = 0; c < ncol; c++) {
      unsigned int i = ls_o.across ? r * ncol + c : c * nrow + r;
      unsigned int next = ls_o.across ? i + 1 : i + nrow;

      if(i >= n)
        break;

      ls_put(&v[i]);

      /* pad to the column unless nothing follows on this row */
      if(c + 1 < ncol && next < n) {
        for(len = ls_cell_len(&v[i]); len < w[c] + 2; len++)
          buffer_putspace(fd_out->w);
      }
    }

    buffer_putnlflush(fd_out->w);
  }

  alloc_free(w);
}

/* prints sorted entries, preceded by "total N" (512-byte blocks) in a directory listing
 * with -l.
 * ----------------------------------------------------------------------- */
static void
ls_show(struct ls_ent* v, unsigned int n, int in_dir) {
  unsigned int i;

<<<<<<< HEAD
=======
  if(ls_o.long_fmt) {
    ls_wlink = 1;
    ls_wsize = 1;

    for(i = 0; i < n; i++) {
      char buf[FMT_ULONG];
      int w;

      if((w = (int)fmt_ulonglong(buf, v[i].st.st_nlink)) > ls_wlink)
        ls_wlink = w;

      if((w = (int)fmt_ulonglong(buf, v[i].st.st_size)) > ls_wsize)
        ls_wsize = w;
    }
  }

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  if(!ls_o.unsorted)
    qsort(v, n, sizeof(*v), ls_cmp);

  if(in_dir && (ls_o.long_fmt || ls_o.blocks)) {
    unsigned long total = 0;

    for(i = 0; i < n; i++)
      total += (unsigned long)ST_BLOCKS(&v[i].st);

    buffer_puts(fd_out->w, "total ");
    buffer_putulong(fd_out->w, (total + 1) / 2); /* 1024-byte blocks */
    buffer_putnlflush(fd_out->w);
  }

  if(ls_o.comma && !ls_o.long_fmt) {
    size_t col = 0;

    for(i = 0; i < n; i++) {
      size_t w = str_len(v[i].name) + (ls_suffix(v[i].st.st_mode) ? 1 : 0);

      if(i) {
        if(col + 2 + w + 1 > 80) {
          buffer_puts(fd_out->w, ",\n");
          col = 0;
        } else {
          buffer_puts(fd_out->w, ", ");
          col += 2;
        }
      }

      buffer_puts(fd_out->w, v[i].name);
      ls_put_suffix(fd_out->w, v[i].st.st_mode);
      col += w;
    }

    if(n)
      buffer_putnlflush(fd_out->w);

    return;
  }

  if(ls_o.cols && !ls_o.long_fmt) {
    ls_columns(v, n);
    return;
  }

  for(i = 0; i < n; i++)
    ls_print(&v[i]);
}

/* names "dir/name" (or just "name"); the name is kept as it is, the path is built in the arena */
static int
ls_name(struct ls_ent* e, const char* dir, const char* name) {
  size_t need;

  e->name = (char*)name;
  e->path = (char*)name;

  if(!dir)
    return 1;

  need = path_cat(0, 0, dir, str_len(dir), name, str_len(name));

  if(!(e->path = arena_alloc(&ls_a, need + 1, 1)))
    return 0;

  path_cat(e->path, need + 1, dir, str_len(dir), name, str_len(name));
  return 1;
}

/* does any option look at more than the name? */
static int
ls_needstat(void) {
  return ls_o.long_fmt || ls_o.blocks || ls_o.inode || ls_o.by_time || ls_o.by_size || ls_o.slash || ls_o.classify ||
         ls_o.color || ls_o.follow_all;
}

/* lstat()s (or stat()s, with -L, and -H for an operand) the entry; 0 when that fails, reported on stderr */
static int
ls_stat(char* argv[], struct ls_ent* e, int operand) {
  if((ls_o.follow_all || (ls_o.follow_cmd && operand)) && stat(e->path, &e->st) == 0) {
    /* followed */
  } else if(lstat(e->path, &e->st) == -1) {
    builtin_error(argv, e->path);
    return 0;
  }

  e->dir = S_ISDIR(e->st.st_mode);
  return 1;
}

/* the entry for record rec of directory dir: stat()ed only if an option wants more than the
 * name, or the directory did not say what it is; 0 when that fails
 * ----------------------------------------------------------------------- */
static int
ls_entry(char* argv[], struct ls_ent* e, const char* dir, const char* rec) {
  int type = dirlist_type(rec);

  if(!ls_name(e, dir, dirlist_name(rec)))
    return 0;

  if(ls_needstat() || type == DL_UNKNOWN)
    return ls_stat(argv, e, 0);

  e->dir = type == DL_DIR;
  return 1;
}

<<<<<<< HEAD
/* lists one directory; with -R then descends into each subdirectory, headed "path:" */
static int
ls_dir(char* argv[], const char* path, int header) {
=======
/* the already-listed directories of a -R walk: -L must not list one of them again */
struct ls_anc {
  const struct ls_anc* up;
  dev_t dev;
  ino_t ino;
};

/* lists one directory; with -R then descends into each subdirectory, headed "path:" */
static int
ls_dir(char* argv[], const char* path, int header, int sep, const struct ls_anc* up) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  arena_pos pos = arena_tell(&ls_a);
  struct dirlist d = dirlist_read(&ls_a, path, ls_o.all ? DIRLIST_DOTS : ls_o.almost ? 0 : DIRLIST_NOHIDDEN);
  struct ls_ent* v;
  const char* p;
<<<<<<< HEAD
  unsigned int n = 0, i;
  int ret = 0;

=======
  const struct ls_anc* a;
  struct ls_anc self;
  unsigned int n = 0, i;
  int ret = 0;

  if(ls_o.recurse) {
    struct stat st;

    if(stat(path, &st) == 0) {
      for(a = up; a; a = a->up)
        if(a->dev == st.st_dev && a->ino == st.st_ino) {
          builtin_errmsg(argv, (char*)path, "not listing already-listed directory");
          return 1;
        }

      self.up = up;
      self.dev = st.st_dev;
      self.ino = st.st_ino;
      up = &self;
    }
  }

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  if(!d.s)
    return builtin_error(argv, (char*)path);

  if(!(v = arena_newn(&ls_a, struct ls_ent, d.n + 1))) {
    arena_rewind(&ls_a, pos);
    return builtin_error(argv, (char*)path);
  }

  if(header) {
<<<<<<< HEAD
=======
    if(sep)
      buffer_putnlflush(fd_out->w);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    buffer_puts(fd_out->w, path);
    buffer_putc(fd_out->w, ':');
    buffer_putnlflush(fd_out->w);
  }

  dirlist_foreach(p, d) {
    if(ls_entry(argv, &v[n], path, p))
      n++;
    else
      ret = 1;
  }

  ls_show(v, n, 1);

  if(ls_o.recurse)
    for(i = 0; i < n; i++)
<<<<<<< HEAD
      if(v[i].dir && str_diff(v[i].name, ".") && str_diff(v[i].name, "..")) {
        buffer_putnlflush(fd_out->w);

        if(ls_dir(argv, v[i].path, 1))
          ret = 1;
      }
=======
      if(v[i].dir && str_diff(v[i].name, ".") && str_diff(v[i].name, "..") && !fd_write_failed())
        if(ls_dir(argv, v[i].path, 1, 1, up))
          ret = 1;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

  arena_rewind(&ls_a, pos);
  return ret;
}

const char help_ls[] = "    List directory contents.\n"
                       "\n"
                       "    -a              include entries starting with '.', and '.' and '..'\n"
                       "    -A              like -a, without '.' and '..'\n"
                       "    -d              list directories themselves, not their contents\n"
                       "    -f              all entries, in directory order (-a, no sorting)\n"
                       "    -F              mark directories '/', executables '*', links '@', fifos '|'\n"
                       "    -i              print the inode number first\n"
                       "    -l              long format: mode, links, owner, group, size, date\n"
                       "    -n              like -l with numeric owner and group ids\n"
                       "    -g              like -l without the owner\n"
                       "    -o              like -l without the group\n"
                       "    -q              print unprintable name bytes as '?'\n"
                       "    -s              precede each entry by its size in 1024-byte blocks\n"
                       "    -m              stream format: names separated by \", \"\n"
                       "    -C, -x          columns, filled down (-C) or across (-x), $COLUMNS wide (80)\n"
                       "    -H              follow symlinks given as operands\n"
                       "    -L              follow all symlinks\n"
                       "    -k              accepted (blocks are 1024 bytes)\n"
                       "    -c, -u          use the change / access time for -t and -l\n"
                       "    -p              mark directories with '/'\n"
                       "    -R              list subdirectories recursively\n"
                       "    -r              reverse the sort order\n"
                       "    -S              sort by size, largest first\n"
                       "    -t              sort by modification time, newest first\n"
                       "    -1              one entry per line (default)\n"
                       "    --color[=WHEN]  colour names: yes (default), no, auto (a terminal, no NO_COLOR)\n"
                       "                    dirs light blue, symlinks cyan, executables yellow\n"
                       "    long names: --all -a, --almost-all -A, --directory -d, --classify -F, --recursive -R,\n"
                       "    --reverse -r, --inode -i, --dereference -L, --size -s, --numeric-uid-gid -n\n"
                       "    file            file or directory to list; defaults to '.'\n";

int
builtin_ls(int argc, char* argv[]) {
  int c, ret = 0, nargs, i;
  char* single_dot[] = {".", NULL};
  char** args;
  struct ls_ent *files, *dirs;
  unsigned int nfiles = 0, ndirs = 0, j;

  byte_zero(&ls_o, sizeof(ls_o));

  while((c = shell_getopt_long(argc, argv, "AaCcdFfgHiklLmnopqRrSstux1", "all=a almost-all=A directory=d classify=F recursive=R reverse=r inode=i dereference=L dereference-command-line=H size=s numeric-uid-gid=n hide-control-chars=q color?=G")) > 0) {
    switch(c) {
      case 'A': ls_o.almost = 1; break;
      case 'a': ls_o.all = 1; break;
      case 'd': ls_o.dirs = 1; break;
      case 'F': ls_o.classify = 1; break;
      case 'f': ls_o.unsorted = ls_o.all = 1; break;
      case 'i': ls_o.inode = 1; break;
      case 'l': ls_o.long_fmt = 1; break;
      case 'n': ls_o.long_fmt = ls_o.numeric = 1; break;
      case 'g': ls_o.long_fmt = ls_o.noowner = 1; break;
      case 'o': ls_o.long_fmt = ls_o.nogroup = 1; break;
      case 'q': ls_o.quote = 1; break;
      case 's': ls_o.blocks = 1; break;
      case 'm': ls_o.comma = 1; ls_o.cols = ls_o.across = 0; break;
      case 'C': ls_o.cols = 1; ls_o.across = ls_o.comma = 0; break;
      case 'x': ls_o.cols = ls_o.across = 1; ls_o.comma = 0; break;
      case 'H': ls_o.follow_cmd = 1; ls_o.follow_all = 0; break;
      case 'L': ls_o.follow_all = 1; ls_o.follow_cmd = 0; break;
      case 'k': break; /* blocks are 1024 bytes already */
      case 'c': ls_o.use_c = 1; ls_o.use_u = 0; break;
      case 'u': ls_o.use_u = 1; ls_o.use_c = 0; break;
      case 'p': ls_o.slash = 1; break;
      case 'R': ls_o.recurse = 1; break;
      case 'r': ls_o.reverse = 1; break;
      case 'S': ls_o.by_size = 1; break;
      case 't': ls_o.by_time = 1; break;
      case 'G': {
        const char* a = shell_optarg;
        const char* t;

        if(!a || str_equal(a, "yes") || str_equal(a, "always") || str_equal(a, "force"))
          ls_o.color = 1;
        else if(str_equal(a, "auto") || str_equal(a, "tty") || str_equal(a, "if-tty"))
          ls_o.color = isatty(fd_out->e) && (t = var_value("TERM", NULL)) && str_diff(t, "dumb") && !((t = var_value("NO_COLOR", NULL)) && *t);
        else if(!str_equal(a, "no") && !str_equal(a, "never") && !str_equal(a, "none")) {
          builtin_errmsg(argv, "--color", "invalid argument");
          return 2;
        }
        break;
      }
      case '1': ls_o.cols = ls_o.across = ls_o.comma = 0; break;
      default: return builtin_invopt(argv);
    }
  }

  args = &argv[shell_optind];
  nargs = argc - shell_optind;

  if(!nargs) {
    args = single_dot;
    nargs = 1;
  }

  /* POSIX: every non-directory operand first, then each directory; a symlink to a
     directory is a directory unless -l (or -d) asks about the link itself */
  arena_init(&ls_a, &arena_heap, 0);
  files = arena_newn(&ls_a, struct ls_ent, nargs);
  dirs = arena_newn(&ls_a, struct ls_ent, nargs);

  if(!files || !dirs) {
    arena_free(&ls_a);
    return builtin_error(argv, argv[0]);
  }

  for(i = 0; i < nargs; i++) {
    struct ls_ent e;
    struct stat st;

    if(!ls_name(&e, NULL, args[i]) || !ls_stat(argv, &e, 1)) {
      ret = 1;
      continue;
    }

    if(!ls_o.dirs && !(ls_o.long_fmt && S_ISLNK(e.st.st_mode)) && stat(e.path, &st) == 0 && S_ISDIR(st.st_mode))
      dirs[ndirs++] = e;
    else
      files[nfiles++] = e;
  }

  ls_show(files, nfiles, 0);

  if(!ls_o.unsorted)
    qsort(dirs, ndirs, sizeof(*dirs), ls_cmp);

<<<<<<< HEAD
  for(j = 0; j < ndirs; j++) {
    if(nfiles || j)
      buffer_putnlflush(fd_out->w);

    if(ls_dir(argv, dirs[j].path, nargs > 1 || ls_o.recurse))
=======
  for(j = 0; j < ndirs && !fd_write_failed(); j++) {
    if(ls_dir(argv, dirs[j].path, nargs > 1 || ls_o.recurse, nfiles || j, NULL))
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      ret = 1;
  }

  arena_free(&ls_a);
  return ret;
}
#endif /* BUILTIN_LS */
