#include "builtin_config.h"

#if BUILTIN_FIND

#include "../../builtin.h"
#include "../../exec.h"
#include "../../fdtable.h"
#include "../../re-compat.h"
#include "../../../lib/alloc.h"
#include "../../../lib/byte.h"
#include "../../../lib/shell.h"
#include "../../../lib/stralloc.h"
#include "../../../lib/str.h"
#include "../../../lib/path.h"
#include "../../../lib/unix.h"
#include "../../../lib/walk.h"
#include "../../../lib/scan.h"
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

<<<<<<< HEAD
=======
#if defined(HAVE_GETPWNAM) || defined(HAVE_GETPWUID)
#include <pwd.h>
#endif
#if defined(HAVE_GETGRNAM) || defined(HAVE_GETGRGID)
#include <grp.h>
#endif

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
/* >0 while the right side of a && or || that is not needed is parsed: no actions run */
static int find_dry, find_bad;
static int find_failed;               /* an -exec, -delete or traversal error: exit status 1 */
static int find_prune;                /* -prune was evaluated for the current directory */
static int find_quit;                 /* -quit was evaluated: stop the whole walk */
static int find_depth;                /* -depth or -delete: a directory's contents before the directory itself */
static int find_xdev;                 /* -xdev, -mount: stay on the starting point's device */
static int find_delete;               /* -delete is in the expression */
static const struct stat find_nostat; /* stands in for an entry that cannot be stat()ed */
static long find_maxdepth = -1, find_mindepth;
static time_t find_now;
static char** find_argv;
static int find_ere; /* -regextype posix-extended: -regex patterns are EREs, else BREs */

/* -regex/-iregex, compiled when first used; the key is the argv index of the primary */
#define FIND_RES 8
static struct findre {
  int key;
  rx_t re;
} find_res[FIND_RES];
static int find_nres;

/* "-exec ... {} +": paths gathered per -exec, run when the walk ends or the batch is large */
#define FIND_BATCHES 8
#define FIND_BATCH_MAX 65536
static struct execbatch {
  int key;         /* argv index of the -exec token */
  int first, last; /* command words are argv[first..last), "{}" and "+" excluded */
  size_t count;    /* paths held */
  stralloc paths;  /* NUL-separated */
} find_batches[FIND_BATCHES];
static int find_nbatches;

/* "N", "+N" or "-N" -> cmp 0, 1 or -1 and *n; returns 0 if s is not a number */
static int
find_num(const char* s, int* cmp, unsigned long* n) {
  *cmp = *s == '+' ? 1 : *s == '-' ? -1 : 0;
  s += *cmp != 0;
  return *s && scan_ulong(s, n) == str_len(s);
}

static int
find_compare(int cmp, unsigned long long v, unsigned long long n) {
  return cmp > 0 ? v > n : cmp < 0 ? v < n : v == n;
}

/* runs argv[first..last) through the shell's dispatch with "{}" replaced by each of paths
 * (plain run: one path; batch: all of them appended). builtins, functions and programs all work. */
static int
find_run(char* argv[], int first, int last, const char* const* paths, size_t npaths, int replace) {
  int n = last - first, ac = 0, ret;
  size_t total = (size_t)n + (replace ? 0 : npaths);
  char** v = alloc((total + 1) * sizeof(char*));
  stralloc* subs = alloc((total + 1) * sizeof(stralloc));
  struct command cmd;

  if(!v || !subs) {
    builtin_error(argv, "-exec");
    return 1;
  }

  for(size_t k = 0; k < total; k++)
    stralloc_init(&subs[k]);

  for(int i = first; i < last; i++) {
    const char* a = argv[i];
    size_t pos;

    if(replace && str_chr(a, '{') != str_len(a)) {
      while(*a) {
        pos = str_chr(a, '{');
        stralloc_catb(&subs[ac], a, pos);
        a += pos;

        if(a[0] == '{' && a[1] == '}') {
          stralloc_cats(&subs[ac], paths[0]);
          a += 2;
        } else if(*a) {
          stralloc_catc(&subs[ac], *a++);
        }
      }

      stralloc_nul(&subs[ac]);
      v[ac] = subs[ac].s;
    } else {
      v[ac] = (char*)argv[i];
    }

    ac++;
  }

  if(!replace)
    for(size_t k = 0; k < npaths; k++)
      v[ac++] = (char*)paths[k];

  v[ac] = NULL;
  buffer_flush(fd_out->w);
  cmd = exec_hash(v[0], 0);

  if(cmd.ptr) {
    ret = exec_command(&cmd, ac, v, 0);
  } else {
    builtin_errmsg(argv, v[0], "command not found");
    ret = EXIT_NOTFOUND;
  }

  for(size_t k = 0; k < total; k++)
    stralloc_free(&subs[k]);

  alloc_free(subs);
  alloc_free(v);
  return ret;
}

<<<<<<< HEAD
=======
/* -ok: "< command ... path > ? " on stderr; true if the reply line starts with y or Y */
static int
find_ask(char* argv[], int first, const char* path) {
  char c, ans = 0;
  int n = 0;

  buffer_puts(fd_err->w, "< ");
  buffer_puts(fd_err->w, argv[first]);
  buffer_puts(fd_err->w, " ... ");
  buffer_puts(fd_err->w, path);
  buffer_puts(fd_err->w, " > ? ");
  buffer_flush(fd_err->w);

  while(read(fd_in->e, &c, 1) == 1 && c != '\n')
    if(!n++)
      ans = c;

  return ans == 'y' || ans == 'Y';
}

/* -user/-group operand: a name, or a decimal id; -1 (and an error message) if neither */
static long
find_id(char* argv[], const char* s, int group) {
  unsigned long n;

  if(*s && scan_ulong(s, &n) == str_len(s))
    return (long)n;

#if defined(HAVE_GETPWNAM)
  if(!group) {
    struct passwd* pw = getpwnam(s);

    if(pw)
      return (long)pw->pw_uid;
  }
#endif
#if defined(HAVE_GETGRNAM)
  if(group) {
    struct group* gr = getgrnam(s);

    if(gr)
      return (long)gr->gr_gid;
  }
#endif
  builtin_errmsg(argv, group ? "unknown group" : "unknown user", (char*)s);
  return -1;
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
static void
find_flush(char* argv[], struct execbatch* b) {
  const char** paths;
  size_t off = 0;

  if(!b->count)
    return;

  if((paths = (const char**)alloc(b->count * sizeof(char*)))) {
    for(size_t i = 0; i < b->count; i++) {
      paths[i] = b->paths.s + off;
      off += str_len(b->paths.s + off) + 1;
    }

    if(find_run(argv, b->first, b->last, paths, b->count, 0) != 0)
      find_failed = 1;

    alloc_free(paths);
  }

  b->count = 0;
  b->paths.len = 0;
}

static void
find_flush_all(char* argv[]) {
  for(int i = 0; i < find_nbatches; i++) {
    find_flush(argv, &find_batches[i]);
    stralloc_free(&find_batches[i].paths);
  }

  find_nbatches = 0;
}

/* the compiled form of argv[key + 1], compiled on first use; NULL after an error message */
static rx_t*
find_regex(char* argv[], int key, int icase) {
  struct findre* r;
  const char* pat = argv[key + 1];
  unsigned flags = (find_ere ? RX_ERE : 0) | (icase ? RX_ICASE : 0);

  for(int i = 0; i < find_nres; i++)
    if(find_res[i].key == key)
      return &find_res[i].re;

  if(find_nres == FIND_RES) {
    builtin_errmsg(argv, "too many", "-regex");
    return NULL;
  }

  r = &find_res[find_nres];
  rx_init(&r->re);

  if(rx_compile(&r->re, pat, flags)) {
    builtin_errmsg(argv, (char*)pat, "invalid regular expression");
    return NULL;
  }

  r->key = key;
  find_nres++;
  return &r->re;
}

/* does the regular expression match the whole path? (find -regex is anchored at both ends) */
static int
find_regex_match(rx_t* re, const char* path) {
  size_t len = str_len(path);

  return rx_prefix(re, path, len) == (long)len;
}

static void
find_regex_free(void) {
  while(find_nres > 0)
    rx_free(&find_res[--find_nres].re);
}

<<<<<<< HEAD
=======
/* a modified more recently than b; sub-second where st_mtim exists */
static int
find_mtime_newer(const struct stat* a, const struct stat* b) {
#if WINDOWS_NATIVE
  return a->st_mtime > b->st_mtime;
#else
  return a->st_mtim.tv_sec > b->st_mtim.tv_sec || (a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec > b->st_mtim.tv_nsec);
#endif
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
/* the stat of the entry being evaluated, taken only when a test needs it */
static const struct stat*
find_st(struct walk* w) {
  const struct stat* st;

  if(!(st = walk_stat(w))) {
    builtin_error(find_argv, (char*)w->e.path);
    find_failed = 1;
    return &find_nostat;
  }

  return st;
}

/* -empty on a directory: nothing in it, as it is now (a -depth walk has emptied it by then) */
static int
find_empty(struct walk* w) {
  const struct dirlist* kids = walk_kids(w);

  return kids && !kids->n;
}

static int eval_expr(char* argv[], int* i, int end, const char* path, struct walk* w, int* has_action);

static int
eval_primary(char* argv[], int* i, int end, const char* path, struct walk* w, int* has_action) {
  char *arg, *val;

  if(*i >= end)
    return 1;

  arg = argv[*i];

  if(str_equal(arg, "(")) {
    (*i)++;

    int res = eval_expr(argv, i, end, path, w, has_action);

    if(*i < end && str_equal(argv[*i], ")"))
      (*i)++;

    return res;
  }

  if(str_equal(arg, "!")) {
    (*i)++;
    return !eval_primary(argv, i, end, path, w, has_action);
  }

  if(str_equal(arg, "-type")) {
    (*i)++;

    if(*i >= end)
      return 0;

    val = argv[(*i)++];

    if(str_equal(val, "f"))
      return w->e.type == DL_REG;
    if(str_equal(val, "d"))
      return w->e.type == DL_DIR;
    if(str_equal(val, "l"))
      return w->e.type == DL_LNK;
    if(str_equal(val, "b"))
      return S_ISBLK(find_st(w)->st_mode);
    if(str_equal(val, "c"))
      return S_ISCHR(find_st(w)->st_mode);
    if(str_equal(val, "p"))
      return S_ISFIFO(find_st(w)->st_mode);
#ifdef S_ISSOCK
    if(str_equal(val, "s"))
      return S_ISSOCK(find_st(w)->st_mode);
#endif

    return 0;
  }

<<<<<<< HEAD
  /* -newer file: modified more recently than file (whole seconds) */
=======
  /* -newer file: modified more recently than file (nanoseconds where st_mtim exists) */
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  if(str_equal(arg, "-newer")) {
    struct stat ref;

    (*i)++;
    if(*i >= end)
      return 0;

    if(stat(argv[(*i)++], &ref) == -1) {
      builtin_error(argv, argv[*i - 1]);
      find_bad = 1;
      *i = end;
      return 0;
    }

<<<<<<< HEAD
    return find_st(w)->st_mtime > ref.st_mtime;
=======
    return find_mtime_newer(find_st(w), &ref);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  }

  /* -links n: link count is n, more than n (+n) or less than n (-n) */
  if(str_equal(arg, "-links")) {
    char* s;
    unsigned long n;

    (*i)++;
    if(*i >= end)
      return 0;

    s = argv[(*i)++];

    if(scan_ulong(s + (*s == '+' || *s == '-'), &n) == 0 || s[str_len(s) - 1] < '0' || s[str_len(s) - 1] > '9') {
      builtin_errmsg(argv, "bad number", s);
      find_bad = 1;
      *i = end;
      return 0;
    }

    return find_compare(*s == '+' ? 1 : *s == '-' ? -1 : 0, (unsigned long)find_st(w)->st_nlink, n);
  }

  if(str_equal(arg, "-name") || str_equal(arg, "-iname")) {
    int ignore_case = str_equal(arg, "-iname");

    (*i)++;

    if(*i >= end)
      return 0;

    char* pat = argv[(*i)++];
    size_t blen;
    const char* base = path_basename(path, str_len(path), &blen);

    if(ignore_case) {
      stralloc lp, lb;
      int m;

      stralloc_init(&lp);
      stralloc_init(&lb);
      stralloc_copys(&lp, pat);
      stralloc_copyb(&lb, base, blen);

      for(size_t k = 0; k < lp.len; k++)
        if(lp.s[k] >= 'A' && lp.s[k] <= 'Z')
          lp.s[k] += 'a' - 'A';

      for(size_t k = 0; k < lb.len; k++)
        if(lb.s[k] >= 'A' && lb.s[k] <= 'Z')
          lb.s[k] += 'a' - 'A';

      m = path_fnmatch(lp.s, lp.len, lb.s, lb.len, 0) == 0;
      stralloc_free(&lp);
      stralloc_free(&lb);
      return m;
    }

    return path_fnmatch(pat, str_len(pat), base, blen, 0) == 0;
  }

  /* -regex/-iregex PATTERN: PATTERN matches the whole path; -regextype was read up front */
  if(str_equal(arg, "-regex") || str_equal(arg, "-iregex")) {
    rx_t* re;
    int key = *i;

    (*i)++;
    if(*i >= end)
      return 0;

    (*i)++;
    re = find_regex(argv, key, arg[1] == 'i');

    if(!re) {
      find_bad = 1;
      *i = end;
      return 0;
    }

    return find_regex_match(re, path);
  }

  if(str_equal(arg, "-regextype")) {
    *i += 2;
    return 1;
  }

  if(str_equal(arg, "-path")) {
    char* pat;

    (*i)++;
    if(*i >= end)
      return 0;

    pat = argv[(*i)++];
    return path_fnmatch(pat, str_len(pat), path, str_len(path), 0) == 0;
  }

  if(str_equal(arg, "-not")) {
    (*i)++;
    return !eval_primary(argv, i, end, path, w, has_action);
  }

<<<<<<< HEAD
  /* -exec cmd {} ;   -exec cmd {} +   ('{}' anywhere in a word with ';', last word with '+') */
  if(str_equal(arg, "-exec")) {
    int first = *i + 1, j, plus = 0;
=======
  /* -user/-group NAME|ID: owner; -nouser/-nogroup: owner id has no passwd/group entry */
  if(str_equal(arg, "-user") || str_equal(arg, "-group")) {
    int group = arg[1] == 'g';
    long id;

    (*i)++;
    if(*i >= end)
      return 0;

    if((id = find_id(argv, argv[(*i)++], group)) < 0) {
      find_bad = 1;
      *i = end;
      return 0;
    }

    return (unsigned long)id == (group ? (unsigned long)find_st(w)->st_gid : (unsigned long)find_st(w)->st_uid);
  }

  if(str_equal(arg, "-nouser") || str_equal(arg, "-nogroup")) {
    int group = arg[3] == 'g';

    (*i)++;
#if defined(HAVE_GETPWUID)
    if(!group)
      return getpwuid(find_st(w)->st_uid) == NULL;
#endif
#if defined(HAVE_GETGRGID)
    if(group)
      return getgrgid(find_st(w)->st_gid) == NULL;
#endif
    return 0;
  }

  /* -exec cmd {} ;   -exec cmd {} +   ('{}' anywhere in a word with ';', last word with '+')
   * -ok cmd {} ;     like -exec ... ; but asks first */
  if(str_equal(arg, "-exec") || str_equal(arg, "-ok")) {
    int ok = arg[1] == 'o', first = *i + 1, j, plus = 0;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

    for(j = first; j < end; j++) {
      if(str_equal(argv[j], ";"))
        break;

<<<<<<< HEAD
      if(str_equal(argv[j], "+") && j > first && str_equal(argv[j - 1], "{}")) {
=======
      if(!ok && str_equal(argv[j], "+") && j > first && str_equal(argv[j - 1], "{}")) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
        plus = 1;
        break;
      }
    }

    if(j >= end || j == first + plus) {
<<<<<<< HEAD
      builtin_errmsg(argv, "missing argument to", "-exec");
=======
      builtin_errmsg(argv, "missing argument to", arg);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      find_bad = 1;
      *i = end;
      return 0;
    }

    *i = j + 1;
    *has_action = 1;

    if(find_dry)
      return 1;

    if(plus) {
      struct execbatch* b = 0;

      for(int k = 0; k < find_nbatches; k++)
        if(find_batches[k].key == first - 1)
          b = &find_batches[k];

      if(!b && find_nbatches < FIND_BATCHES) {
        b = &find_batches[find_nbatches++];
        b->key = first - 1;
        b->first = first;
        b->last = j - 1;
        b->count = 0;
        stralloc_init(&b->paths);
      }

      if(!b) {
        builtin_errmsg(argv, "too many", "-exec ... +");
        find_bad = 1;
        return 0;
      }

      stralloc_catb(&b->paths, path, str_len(path) + 1);
      b->count++;

      if(b->paths.len > FIND_BATCH_MAX)
        find_flush(argv, b);

      return 1;
    }

<<<<<<< HEAD
=======
    if(ok && !find_ask(argv, first, path))
      return 0;

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    return find_run(argv, first, j, &path, 1, 1) == 0;
  }

  if(str_equal(arg, "-print0")) {
    (*i)++;
    *has_action = 1;

    if(!find_dry) {
      buffer_put(fd_out->w, path, str_len(path) + 1);
      buffer_flush(fd_out->w);
    }

    return 1;
  }

  if(str_equal(arg, "-delete")) {
    (*i)++;
    *has_action = 1;

    if(find_dry)
      return 1;

    if((w->e.type == DL_DIR ? rmdir(path) : unlink(path)) == -1) {
      builtin_error(argv, (char*)path);
      find_failed = 1;
      return 0;
    }

    return 1;
  }

  if(str_equal(arg, "-prune")) {
    (*i)++;

    if(!find_dry)
      find_prune = 1;

    return 1;
  }

  if(str_equal(arg, "-quit")) {
    (*i)++;

    if(!find_dry)
      find_quit = 1;

    return 1;
  }

  /* -depth, -xdev, -mount were read up front; they are always true here */
  if(str_equal(arg, "-depth") || str_equal(arg, "-xdev") || str_equal(arg, "-mount")) {
    (*i)++;
    return 1;
  }

  if(str_equal(arg, "-empty")) {
    (*i)++;
    return w->e.type == DL_REG ? find_st(w)->st_size == 0 : w->e.type == DL_DIR ? find_empty(w) : 0;
  }

  if(str_equal(arg, "-readable") || str_equal(arg, "-writable") || str_equal(arg, "-executable")) {
    (*i)++;
    return access(path, arg[1] == 'r' ? R_OK : arg[1] == 'w' ? W_OK : X_OK) == 0;
  }

  /* -size [+-]N[bcwkMG]: size in units of N, rounded up (default 512-byte blocks) */
  if(str_equal(arg, "-size")) {
    char num[32], *s;
    int cmp;
    unsigned long n;
    unsigned long long unit = 512;
    size_t l;

    (*i)++;
    if(*i >= end)
      return 0;

    s = argv[(*i)++];
    l = str_len(s);

    if(l > 0 && str_chr("bcwkMG", s[l - 1]) < 6) {
      unit = s[l - 1] == 'c'   ? 1
             : s[l - 1] == 'w' ? 2
             : s[l - 1] == 'k' ? 1024
             : s[l - 1] == 'M' ? 1048576ULL
             : s[l - 1] == 'G' ? 1073741824ULL
                               : 512;
      l--;
    }

    if(l >= sizeof(num))
      l = sizeof(num) - 1;

    byte_copy(num, l, s);
    num[l] = '\0';

    if(!find_num(num, &cmp, &n)) {
      builtin_errmsg(argv, "bad number", s);
      find_bad = 1;
      *i = end;
      return 0;
    }

    return find_compare(cmp, ((unsigned long long)find_st(w)->st_size + unit - 1) / unit, n);
  }

  /* -mtime/-atime/-ctime N (days, rounded down), -mmin/-amin/-cmin N (minutes, rounded up) */
  if(arg[0] == '-' && (arg[1] == 'm' || arg[1] == 'a' || arg[1] == 'c') &&
     (str_equal(arg + 2, "time") || str_equal(arg + 2, "min"))) {
    int cmp, mins = arg[2] == 'm';
    unsigned long n;
    time_t t = arg[1] == 'm' ? find_st(w)->st_mtime : arg[1] == 'a' ? find_st(w)->st_atime : find_st(w)->st_ctime;
    long long age = (long long)find_now - (long long)t;

    (*i)++;
    if(*i >= end)
      return 0;

    if(!find_num(argv[*i], &cmp, &n)) {
      builtin_errmsg(argv, "bad number", argv[*i]);
      find_bad = 1;
      *i = end;
      return 0;
    }

    (*i)++;

    if(age < 0)
      age = 0;

    return find_compare(cmp, mins ? (unsigned long long)(age + 59) / 60 : (unsigned long long)age / 86400, n);
  }

  /* -perm MODE (exact), -perm -MODE (all bits set), -perm /MODE (any bit set); MODE is octal */
  if(str_equal(arg, "-perm")) {
    char* s;
    unsigned long m;
    mode_t mode;
    int kind;

    (*i)++;
    if(*i >= end)
      return 0;

    s = argv[(*i)++];
    kind = *s == '-' ? 1 : *s == '/' ? 2 : 0;
    s += kind != 0;

    if(!*s || scan_8long(s, &m) != str_len(s)) {
      builtin_errmsg(argv, "bad mode", s);
      find_bad = 1;
      *i = end;
      return 0;
    }

    mode = find_st(w)->st_mode;
    return kind == 1 ? (mode & m) == m : kind == 2 ? (mode & m) != 0 || m == 0 : (mode & 07777) == m;
  }

  /* -maxdepth/-mindepth were read up front; they are always true here */
  if(str_equal(arg, "-maxdepth") || str_equal(arg, "-mindepth")) {
    *i += 2;
    return 1;
  }

  if(str_equal(arg, "-true")) {
    (*i)++;
    return 1;
  }

  if(str_equal(arg, "-false")) {
    (*i)++;
    return 0;
  }

  if(str_equal(arg, "-print")) {
    (*i)++;
    *has_action = 1;

    if(!find_dry) {
      buffer_putm_internal(fd_out->w, path, 0);
      buffer_putnlflush(fd_out->w);
    }

    return 1;
  }

  /* anything else is not understood: stop here instead of looping on it */
  builtin_errmsg(argv, "unknown predicate", arg);
  find_bad = 1;
  *i = end;
  return 0;
}

static int
eval_term(char* argv[], int* i, int end, const char* path, struct walk* w, int* has_action) {
  int rhs, lhs = eval_primary(argv, i, end, path, w, has_action);

  while(*i < end) {
    char* op = argv[*i];

    if(str_equal(op, "-o") || str_equal(op, "-or") || str_equal(op, ")"))
      break;

    if(str_equal(op, "-a") || str_equal(op, "-and"))
      (*i)++;

    find_dry += !lhs;
    rhs = eval_primary(argv, i, end, path, w, has_action);
    find_dry -= !lhs;
    lhs = lhs && rhs;
  }

  return lhs;
}

static int
eval_expr(char* argv[], int* i, int end, const char* path, struct walk* w, int* has_action) {
  int lhs = eval_term(argv, i, end, path, w, has_action);

  while(*i < end) {
    char* op = argv[*i];

    if(str_equal(op, "-o") || str_equal(op, "-or")) {
      (*i)++;
      int rhs;

      find_dry += !!lhs;
      rhs = eval_term(argv, i, end, path, w, has_action);
      find_dry -= !!lhs;
      lhs = lhs || rhs;
    } else
      break;
  }

  return lhs;
}

/* evaluates the expression for the walk's current entry; prints the path when the expression has no action */
static void
find_visit(char* argv[], int expr_start, int expr_end, struct walk* w) {
  int i = expr_start, has_action = 0;

  if(w->e.depth >= find_mindepth && eval_expr(argv, &i, expr_end, w->e.path, w, &has_action) && !has_action) {
    buffer_putm_internal(fd_out->w, w->e.path, 0);
    buffer_putnlflush(fd_out->w);
  }
}

/* walks the tree below one operand; 'follow' is WALK_COMFOLLOW (-H), WALK_LOGICAL (-L) or 0 (-P).
 * Returns 1 if anything could not be read.
 * ----------------------------------------------------------------------- */
static int
find_tree(char* argv[], int expr_start, int expr_end, const char* root, unsigned follow) {
  struct walk w;
  struct walk_ent* e;
  size_t n = str_len(root);
  int ret = 0;

  /* "link/" names the directory behind the link, as the kernel resolves it
     (not for -delete: it must never reach through a link) */
  if(!find_delete && n && root[n - 1] == '/')
    follow |= WALK_COMFOLLOW;

  if(walk_open(&w,
               root,
               follow | WALK_ERR | WALK_CYCLE | (find_depth ? WALK_POST : WALK_PRE) | (find_xdev ? WALK_XDEV : 0))) {
    builtin_error(argv, (char*)root);
    return 1;
  }

  w.maxdepth = (int)find_maxdepth;

  while((e = walk_read(&w))) {
    if(e->phase == WALK_ERR) {
      errno = e->err;
      builtin_error(argv, (char*)e->path);
      ret = 1;
      continue;
    }

    if(e->phase == WALK_CYCLE) {
      buffer_putm_internal(fd_err->w, argv[0], ": file system loop detected '", e->path, "'", 0);
      buffer_putnlflush(fd_err->w);
      ret = 1;
      continue;
    }

    find_prune = 0;
    find_visit(argv, expr_start, expr_end, &w);

<<<<<<< HEAD
    if(find_bad || find_quit)
=======
    if(find_bad || find_quit || fd_write_failed())
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      break;

    /* -prune does nothing under -depth: the directory is done by then */
    if(find_prune && e->phase == WALK_PRE)
      walk_skip(&w);
  }

  walk_close(&w);
  return find_bad ? 1 : ret;
}

const char help_find[] =
    "    Search for files in a directory hierarchy.\n"
    "    find [-H|-L|-P] [PATH...] [EXPRESSION]   (PATH defaults to \".\")\n"
    "\n"
    "    -H              dereference command-line symbolic links\n"
    "    -L              dereference all symbolic links\n"
    "    -P              never dereference symbolic links (default)\n"
    "\n"
    "    Tests:   -name -iname -path -regex -iregex PATTERN, -type [fdlbcps], -newer FILE, -links N,\n"
    "             -size [+-]N[bcwkMG], -mtime -atime -ctime N, -mmin -amin -cmin N,\n"
<<<<<<< HEAD
    "             -perm [-/]MODE, -empty, -readable, -writable, -executable\n"
=======
    "             -perm [-/]MODE, -empty, -readable, -writable, -executable,\n"
    "             -user NAME|ID, -group NAME|ID, -nouser, -nogroup\n"
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    "    Options: -maxdepth N, -mindepth N, -depth, -xdev (-mount),\n"
    "             -regextype posix-basic|posix-extended (default posix-basic)\n"
    "    Actions: -print, -print0, -delete, -prune, -quit,\n"
    "             -exec COMMAND ... ;   run COMMAND for each file, '{}' is the path\n"
    "             -exec COMMAND ... {} +   run COMMAND once with many paths\n"
<<<<<<< HEAD
=======
    "             -ok COMMAND ... ;   like -exec ... ; but asks on stderr first\n"
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    "    Operators: ( ) ! -not -a -and -o -or\n"
    "\n"
    "    COMMAND is run by the shell itself, so builtins and functions work,\n"
    "    e.g. find -type f -name '*.sh' -exec source {} \\;\n";

int
builtin_find(int argc, char* argv[]) {
  unsigned follow = 0;
  int first = 1, expr_start, failed = 0;

  /* -H/-L/-P only when they are whole arguments: "-type" is an expression, not option letters */
  for(; argv[first]; first++) {
    if(str_equal(argv[first], "-P"))
      follow = 0;
    else if(str_equal(argv[first], "-H"))
      follow = WALK_COMFOLLOW;
    else if(str_equal(argv[first], "-L"))
      follow = WALK_LOGICAL;
    else
      break;
  }

  expr_start = first;

  while(argv[expr_start] && argv[expr_start][0] != '-' && !str_equal(argv[expr_start], "(") &&
        !str_equal(argv[expr_start], "!"))
    expr_start++;

  find_dry = find_bad = find_failed = find_prune = find_quit = 0;
  find_depth = find_xdev = find_ere = find_delete = 0;
  find_maxdepth = -1;
  find_mindepth = 0;
  find_nbatches = 0;
  find_nres = 0;
  find_argv = argv;
  find_now = time(NULL);

  for(int i = expr_start; i < argc; i++) {
    unsigned long v;

    if(i + 1 < argc && str_equal(argv[i], "-maxdepth") && scan_ulong(argv[i + 1], &v) > 0)
      find_maxdepth = (long)v;
    else if(i + 1 < argc && str_equal(argv[i], "-mindepth") && scan_ulong(argv[i + 1], &v) > 0)
      find_mindepth = (long)v;
    else if(str_equal(argv[i], "-depth") || str_equal(argv[i], "-delete"))
      find_depth = 1, find_delete |= str_equal(argv[i], "-delete");
    else if(str_equal(argv[i], "-xdev") || str_equal(argv[i], "-mount"))
      find_xdev = 1;
    else if(i + 1 < argc && str_equal(argv[i], "-regextype"))
      find_ere = str_equal(argv[i + 1], "posix-extended") || str_equal(argv[i + 1], "egrep") ||
                 str_equal(argv[i + 1], "extended");
  }

  /* -delete removes what the walk reaches: a followed symlink would put the
     files behind it in reach too */
  if(find_delete && follow) {
    builtin_errmsg(argv, "-delete", "cannot be combined with -H or -L");
    return 1;
  }

  if(expr_start == first) {
    if(find_tree(argv, first, argc, ".", follow))
      failed = 1;
  } else
<<<<<<< HEAD
    for(int i = first; i < expr_start && !find_quit; i++)
=======
    for(int i = first; i < expr_start && !find_quit && !fd_write_failed(); i++)
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      if(find_tree(argv, expr_start, argc, argv[i], follow))
        failed = 1;

  find_flush_all(argv);
  find_regex_free();
  return failed || find_failed;
}
#endif /* BUILTIN_FIND */
