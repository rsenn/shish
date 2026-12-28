#include "builtin_config.h"

#if BUILTIN_PS

#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../lib/alloc.h"
#include "../../../lib/byte.h"
#include "../../../lib/fmt.h"
#include "../../../lib/open.h"
#include "../../../lib/scan.h"
#include "../../../lib/str.h"
#include "../../../lib/stralloc.h"
#include "../../../lib/uint64.h"
#include <dirent.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

const char help_ps[] = "    Report process status.\n"
                       "\n"
                       "    -e, -A          every process (default: those of this user on this terminal)\n"
                       "    -f              full format: UID, PID, PPID, STIME, TTY, TIME and the command line\n"
                       "    -p list         only these process ids (comma or blank separated)\n"
                       "    -o format       columns: pid ppid pgid sid uid user ni stat tty stime time comm args\n"
                       "                    etime etimes vsz rss pcpu pmem pri lstart; aliases cmd command nice state %cpu %mem;\n"
                       "                    name=HEADING sets a heading, name= none (all none: no header line)\n"
                       "    --sort list     order by up to 4 of the keywords, comma separated; -key descends\n";

/* what the columns show about a process */
struct proc {
  int64 ppid, pgid, sid, tty, nice, ticks, start, prio, vsize, rss;
  uid_t uid;
  char state;
  stralloc comm, cmd;
};

typedef enum { C_PID, C_PPID, C_PGID, C_SID, C_UID, C_USER, C_NI, C_STAT, C_TTY, C_STIME, C_TIME, C_COMM, C_ARGS, C_ETIME, C_ETIMES, C_VSZ, C_RSS, C_PCPU, C_PMEM, C_PRI, C_LSTART } col_id;

/* keyword, heading, width; widths of text columns are padded on the right */
static const struct col {
  const char* name;
  const char* head;
  unsigned char w;
  unsigned left : 1;
} cols[] = {
    {"pid", "PID", 7, 0},
    {"ppid", "PPID", 7, 0},
    {"pgid", "PGID", 7, 0},
    {"sid", "SID", 7, 0},
    {"uid", "UID", 7, 0},
    {"user", "USER", 8, 1},
    {"ni", "NI", 3, 0},
    {"stat", "STAT", 4, 1},
    {"tty", "TTY", 8, 1},
    {"stime", "STIME", 5, 0},
    {"time", "TIME", 8, 0},
    {"comm", "COMMAND", 0, 1},
    {"args", "COMMAND", 0, 1},
    {"etime", "ELAPSED", 11, 0},
    {"etimes", "ELAPSED", 7, 0},
    {"vsz", "VSZ", 7, 0},
    {"rss", "RSS", 6, 0},
    {"pcpu", "%CPU", 4, 0},
    {"pmem", "%MEM", 4, 0},
    {"pri", "PRI", 3, 0},
    {"lstart", "STARTED", 24, 1},
};

/* procps spellings of the keywords above */
static const struct alias {
  const char* name;
  const char* head;
  col_id id;
} aliases[] = {
    {"cmd", "CMD", C_ARGS},
    {"command", "COMMAND", C_ARGS},
    {"nice", "NI", C_NI},
    {"state", "S", C_STAT},
    {"%cpu", "%CPU", C_PCPU},
    {"%mem", "%MEM", C_PMEM},
    {"start_time", "START", C_STIME},
};

enum { NCOLS = sizeof(cols) / sizeof(cols[0]), MAXSEL = 16, MAXPID = 64, MAXKEY = 4 };

/* --sort: one key, and a row waiting to be sorted */
struct key {
  col_id id;
  unsigned desc : 1;
};

struct row {
  size_t off, len; /* the output line in the shared text */
  struct {
    int64 n;         /* a numeric key */
    size_t off, len; /* a text key, in the shared text */
  } k[MAXKEY];
};

/* the fields of /proc/PID/stat after the command name; state is 0 */
enum { F_STATE, F_PPID, F_PGRP, F_SESSION, F_TTY, F_UTIME = 11, F_STIME, F_PRIO = 15, F_NICE = 16, F_START = 19, F_VSIZE = 20, F_RSS, F_N };

/* fill p from /proc/pid; 0 or -1 if the process is gone */
static int
read_proc(struct proc* p, const char* pid, stralloc* sa) {
  char path[32];
  struct stat st;
  int64 f[F_N] = {0};
  const char *s, *e;
  size_t n = str_copy(path, "/proc/");
  int i;

  n += str_copy(path + n, pid);
  str_copy(path + n, "/stat");

  if(slurp(path, sa) == -1)
    return -1;

  s = str_chr(sa->s, '(') + sa->s;

  for(e = sa->s + sa->len - 1; e > s && *e != ')'; e--) {}

  if(!*s || e <= s)
    return -1;

  stralloc_zero(&p->comm);
  stralloc_catb(&p->comm, s + 1, (size_t)(e - s - 1));
  p->state = e[2];

  for(s = e + 2, i = 0; i < F_N && *s; i++) {
    while(*s == ' ')
      s++;

    scan_longlong(s, &f[i]);
    s += str_chr(s, ' ');
  }

  p->ppid = f[F_PPID];
  p->pgid = f[F_PGRP];
  p->sid = f[F_SESSION];
  p->tty = f[F_TTY];
  p->nice = f[F_NICE];
  p->ticks = f[F_UTIME] + f[F_STIME];
  p->start = f[F_START];
  p->prio = f[F_PRIO];
  p->vsize = f[F_VSIZE];
  p->rss = f[F_RSS];
  path[n] = '\0';
  p->uid = stat(path, &st) == 0 ? st.st_uid : 0;

  str_copy(path + n, "/cmdline");
  stralloc_zero(&p->cmd);

  if(slurp(path, sa) == 0 && sa->len) {
    for(i = 0; (size_t)i < sa->len; i++) {
      if(!sa->s[i])
        sa->s[i] = ' ';
      else if(sa->s[i] < ' ')
        sa->s[i] = '?';
    }

    for(n = sa->len; n && sa->s[n - 1] == ' '; n--) {}

    stralloc_catb(&p->cmd, sa->s, n);
  }

  return 0;
}

/* the terminal of tty_nr: pts/N, ttyN or ? */
static void
cat_tty(stralloc* t, int64 nr) {
  char b[FMT_ULONG];
  unsigned major = (unsigned)((nr >> 8) & 0xfff), minor = (unsigned)((nr & 0xff) | ((nr >> 12) & 0xfff00));

  if(!nr)
    stralloc_cats(t, "?");
  else {
    stralloc_cats(t, major >= 136 && major <= 143 ? "pts/" : "tty");
    stralloc_catb(t, b, fmt_ulong(b, minor));
  }
}

static void
cat_2(stralloc* t, unsigned long v, size_t w) {
  char b[FMT_ULONG];

  stralloc_catb(t, b, fmt_ulong0(b, v, w));
}

/* HH:MM if started today, else MonDD */
static void
cat_start(stralloc* t, time_t at) {
  static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  struct tm tm, now;
  time_t n = time(0);

  localtime_r(&at, &tm);
  localtime_r(&n, &now);

  if(tm.tm_yday == now.tm_yday && tm.tm_year == now.tm_year) {
    cat_2(t, (unsigned long)tm.tm_hour, 2);
    stralloc_catb(t, ":", 1);
    cat_2(t, (unsigned long)tm.tm_min, 2);
  } else {
    stralloc_catb(t, mon + tm.tm_mon * 3, 3);
    cat_2(t, (unsigned long)tm.tm_mday, 2);
  }
}

/* what the run knows besides the process itself */
struct ctx {
  long hz;
  uint64 boot;
  uid_t last;
  int64 mem; /* MemTotal in kB */
  stralloc name; /* the user name of `last` */
};

static void
cat_num(stralloc* t, int64 v) {
  char b[FMT_ULONG + 1];

  stralloc_catb(t, b, fmt_longlong(b, v));
}

/* [[DD-]HH:]MM:SS */
static void
cat_elapsed(stralloc* t, unsigned long e) {
  if(e >= 86400) {
    cat_num(t, (int64)(e / 86400));
    stralloc_catb(t, "-", 1);
  }

  if(e >= 3600) {
    cat_2(t, e / 3600 % 24, 2);
    stralloc_catb(t, ":", 1);
  }

  cat_2(t, e / 60 % 60, 2);
  stralloc_catb(t, ":", 1);
  cat_2(t, e % 60, 2);
}

/* v / 10 with one decimal: 123 -> "12.3" */
static void
cat_tenths(stralloc* t, unsigned long v) {
  cat_num(t, (int64)(v / 10));
  stralloc_catb(t, ".", 1);
  cat_num(t, (int64)(v % 10));
}

/* CPU use in tenths of a percent over the process' lifetime */
static unsigned long
cpu_tenths(const struct proc* p, const struct ctx* x) {
  time_t at = (time_t)(x->boot + (uint64)p->start / (uint64)x->hz), now = time(0);

  return now > at ? (unsigned long)(p->ticks * 1000 / x->hz / (int64)(now - at)) : 0;
}

/* the text of column c for p */
static void
cat_col(stralloc* t, col_id c, const struct proc* p, struct ctx* x) {
  unsigned long s = (unsigned long)(p->ticks / x->hz);
  time_t at = (time_t)(x->boot + (uint64)p->start / (uint64)x->hz), now = time(0);
  unsigned long el = now > at ? (unsigned long)(now - at) : 0;
  long pg = sysconf(_SC_PAGESIZE) / 1024;

  switch(c) {
    case C_PID: break;
    case C_PPID: cat_num(t, p->ppid); break;
    case C_PGID: cat_num(t, p->pgid); break;
    case C_SID: cat_num(t, p->sid); break;
    case C_UID: cat_num(t, p->uid); break;
    case C_USER:
      if(x->last != p->uid) {
        stralloc_zero(&x->name);

        if(!id_name("/etc/passwd", p->uid, &x->name))
          cat_num(&x->name, p->uid);

        x->last = p->uid;
      }

      stralloc_catb(t, x->name.s, x->name.len);
      break;
    case C_NI: cat_num(t, p->nice); break;
    case C_STAT: stralloc_catb(t, &p->state, 1); break;
    case C_TTY: cat_tty(t, p->tty); break;
    case C_STIME: cat_start(t, (time_t)(x->boot + (uint64)p->start / (uint64)x->hz)); break;
    case C_TIME:
      cat_2(t, s / 3600, 2);
      stralloc_catb(t, ":", 1);
      cat_2(t, s / 60 % 60, 2);
      stralloc_catb(t, ":", 1);
      cat_2(t, s % 60, 2);
      break;
    case C_ETIME: cat_elapsed(t, el); break;
    case C_ETIMES: cat_num(t, (int64)el); break;
    case C_VSZ: cat_num(t, p->vsize / 1024); break;
    case C_RSS: cat_num(t, p->rss * pg); break;
    case C_PCPU: cat_tenths(t, cpu_tenths(p, x)); break;
    case C_PMEM: cat_tenths(t, x->mem ? (unsigned long)(p->rss * pg * 1000 / x->mem) : 0); break;
    case C_PRI: cat_num(t, 39 - p->prio); break;
    case C_LSTART: {
      char b[32];
      struct tm tm;

      localtime_r(&at, &tm);
      stralloc_catb(t, b, strftime(b, sizeof(b), "%a %b %e %H:%M:%S %Y", &tm));
      break;
    }
    case C_COMM: stralloc_catb(t, p->comm.s, p->comm.len); break;
    case C_ARGS:
      if(p->cmd.len)
        stralloc_catb(t, p->cmd.s, p->cmd.len);
      else {
        stralloc_catb(t, "[", 1);
        stralloc_catb(t, p->comm.s, p->comm.len);
        stralloc_catb(t, "]", 1);
      }

      break;
  }
}

/* appends text padded to the column's width, columns separated by a blank */
static void
put_cell(stralloc* o, col_id c, const char* s, size_t len, int last) {
  size_t w = cols[c].w, pad = len < w ? w - len : 0;

  if(!cols[c].left)
    for(; pad; pad--)
      stralloc_catc(o, ' ');

  stralloc_catb(o, s, len);

  if(!last) {
    for(; pad; pad--)
      stralloc_catc(o, ' ');

    stralloc_catc(o, ' ');
  }
}

/* the column named s[0..k), its default heading in *hd; -1 if unknown */
static int
find_column(const char* s, size_t k, const char** hd) {
  size_t i;

  for(i = 0; i < NCOLS; i++)
    if(str_len(cols[i].name) == k && !str_diffn(cols[i].name, s, k)) {
      *hd = cols[i].head;
      return (int)i;
    }

  for(i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++)
    if(str_len(aliases[i].name) == k && !str_diffn(aliases[i].name, s, k)) {
      *hd = aliases[i].head;
      return (int)aliases[i].id;
    }

  return -1;
}

/* --sort list: "[+|-]key,..."; fills key, returns the new count or -1 */
static int
parse_keys(const char* list, struct key* key, int n) {
  while(*list) {
    const char* hd;
    size_t len;
    int i, desc = *list == '-';

    if(desc || *list == '+')
      list++;

    len = str_chr(list, ',');

    if((i = find_column(list, len, &hd)) < 0 || n == MAXKEY)
      return -1;

    key[n].id = (col_id)i;
    key[n++].desc = desc;
    list += len;

    if(*list)
      list++;
  }

  return n;
}

/* the value of a numeric column; text columns are compared as written */
static int
sort_value(col_id c, const struct proc* p, const struct ctx* x, unsigned long pid, int64* v) {
  switch(c) {
    case C_PID: *v = (int64)pid; break;
    case C_PPID: *v = p->ppid; break;
    case C_PGID: *v = p->pgid; break;
    case C_SID: *v = p->sid; break;
    case C_UID: *v = p->uid; break;
    case C_NI: *v = p->nice; break;
    case C_TTY: *v = p->tty; break;
    case C_PRI: *v = 39 - p->prio; break;
    case C_TIME: *v = p->ticks; break;
    case C_STIME:
    case C_LSTART: *v = p->start; break;
    case C_ETIME:
    case C_ETIMES: *v = -p->start; break;
    case C_VSZ: *v = p->vsize; break;
    case C_RSS:
    case C_PMEM: *v = p->rss; break;
    case C_PCPU: *v = (int64)cpu_tenths(p, x); break;
    default: return 0;
  }

  return 1;
}

/* <0, 0 or >0: row a before, equal to or after row b */
static int
row_cmp(const struct row* a, const struct row* b, const struct key* key, int nkey, const char* text) {
  int i;

  for(i = 0; i < nkey; i++) {
    size_t an = a->k[i].len, bn = b->k[i].len;
    int r = (a->k[i].n > b->k[i].n) - (a->k[i].n < b->k[i].n);

    if(!r && !(r = byte_diff(text + a->k[i].off, an < bn ? an : bn, text + b->k[i].off)))
      r = (an > bn) - (an < bn);

    if(r)
      return key[i].desc ? -r : r;
  }

  /* equal keys keep the order they were read in */
  return (a->off > b->off) - (a->off < b->off);
}

/* shell sort */
static void
row_sort(struct row* r, size_t n, const struct key* key, int nkey, const char* text) {
  size_t gap, i, j;

  for(gap = 1; gap < n / 3; gap = gap * 3 + 1) {}

  for(; gap; gap /= 3)
    for(i = gap; i < n; i++) {
      struct row t = r[i];

      for(j = i; j >= gap && row_cmp(&t, &r[j - gap], key, nkey, text) < 0; j -= gap)
        r[j] = r[j - gap];

      r[j] = t;
    }
}

/* -o list: "pid,tty=T ..."; fills sel/head, returns the new count or -1 */
static int
parse_columns(char* list, col_id* sel, const char** head, int n) {
  while(*list) {
    char* eq;
    size_t len, k;
    int i;

    if(*list == ',' || *list == ' ') {
      *list++ = '\0';
      continue;
    }

    len = str_chr(list, ',');
    len = len < str_chr(list, ' ') ? len : str_chr(list, ' ');
    eq = list + str_chr(list, '=');
    k = (size_t)(eq - list) < len ? (size_t)(eq - list) : len;

    {
      const char* hd;

      if((i = find_column(list, k, &hd)) < 0 || n == MAXSEL)
        return -1;

      sel[n] = (col_id)i;
      head[n++] = (size_t)(eq - list) < len ? eq + 1 : hd;
    }

    if(list[len])
      list[len++] = '\0';

    if((size_t)(eq - list) < len && eq[0] == '=')
      *eq = '\0';

    list += len;
  }

  return n;
}

int
builtin_ps(int argc, char* argv[]) {
  static const char* const def_head[] = {"PID", "TTY", "TIME", "CMD"};
  static const char* const full_head[] = {"UID", "PID", "PPID", "STIME", "TTY", "TIME", "CMD"};
  static const col_id def_sel[] = {C_PID, C_TTY, C_TIME, C_COMM};
  static const col_id full_sel[] = {C_USER, C_PID, C_PPID, C_STIME, C_TTY, C_TIME, C_ARGS};
  struct proc p = {0}, me = {0};
  struct ctx x = {0};
  stralloc sa = {0}, cell = {0}, line = {0}, text = {0}, fmt = {0};
  struct key key[MAXKEY];
  struct row* rows = 0;
  size_t nrows = 0, arows = 0, r;
  unsigned need = 0;
  col_id sel[MAXSEL];
  const char* head[MAXSEL];
  unsigned long pids[MAXPID], v;
  struct dirent* e;
  buffer* o = fd_out->w;
  DIR* d;
  int c, i, nsel = 0, npid = 0, nkey = 0, all = 0, full = 0, any = 0;
  char b[FMT_ULONG];

  while((c = shell_getopt_long(argc, argv, "eAfp:o:", "sort:=\001")) > 0) {
    switch(c) {
      case 'e':
      case 'A': all = 1; break;
      case 'f': full = 1; break;
      case 'p':
        for(i = 0; shell_optarg[i];) {
          while(shell_optarg[i] == ',' || shell_optarg[i] == ' ')
            i++;

          if(!shell_optarg[i])
            break;

          if(!(c = (int)scan_ulong(shell_optarg + i, &v)) || npid == MAXPID)
            return builtin_errmsg(argv, shell_optarg, "invalid process id list");

          pids[npid++] = v;
          i += c;
        }

        break;
      case 'o':
        stralloc_zero(&fmt);
        stralloc_cats(&fmt, shell_optarg);
        stralloc_0(&fmt);

        if((nsel = parse_columns(fmt.s, sel, head, nsel)) == -1)
          return builtin_errmsg(argv, shell_optarg, "unknown format keyword");

        break;
      case 1:
        if((nkey = parse_keys(shell_optarg, key, nkey)) == -1)
          return builtin_errmsg(argv, shell_optarg, "unknown sort specifier");

        break;
      default: return builtin_invopt(argv);
    }
  }

  if(!nsel) {
    nsel = full ? 7 : 4;

    for(i = 0; i < nsel; i++) {
      sel[i] = full ? full_sel[i] : def_sel[i];
      head[i] = full ? full_head[i] : def_head[i];
    }
  }

  if((x.hz = sysconf(_SC_CLK_TCK)) <= 0)
    x.hz = 100;

  x.last = (uid_t)-1;
  b[fmt_ulong(b, (unsigned long)getpid())] = 0;
  read_proc(&me, b, &sa);

  for(i = 0; i < nsel; i++)
    need |= 1u << sel[i];

  for(i = 0; i < nkey; i++)
    need |= 1u << key[i].id;

  if(need & 1u << C_PMEM && slurp("/proc/meminfo", &sa) == 0 && !str_diffn(sa.s, "MemTotal:", 9))
      {
      const char* m = sa.s + 9;

      while(*m == ' ')
        m++;

      scan_longlong(m, &x.mem);
    }

  /* the boot time, for the columns that start counting there */
  if(need & (1u << C_STIME | ~0u << C_ETIME) && slurp("/proc/stat", &sa) == 0) {
      const char* s;

      for(s = sa.s; *s; s++) {
        if(!str_diffn(s, "btime ", 6)) {
          scan_ulonglong(s + 6, &x.boot);
          break;
        }

        s += str_chr(s, '\n');

        if(!*s)
          break;
      }
    }

  if(!(d = opendir("/proc")))
    return builtin_error(argv, "/proc");

  for(i = 0; i < nsel; i++)
    if(*head[i])
      any = 1;

  if(any) {
    for(i = 0; i < nsel; i++)
      put_cell(&line, sel[i], head[i], str_len(head[i]), i == nsel - 1);

    buffer_put(o, line.s, line.len);
    buffer_putnlflush(o);
  }

  while((e = readdir(d))) {
    unsigned long pid;
    size_t n = str_len(e->d_name);

    if(!n || scan_ulong(e->d_name, &pid) != n)
      continue;

    if(npid) {
      for(i = 0; i < npid && pids[i] != pid; i++) {}

      if(i == npid)
        continue;
    }

    if(read_proc(&p, e->d_name, &sa) == -1 || (!npid && !all && (p.uid != geteuid() || p.tty != me.tty)))
      continue;

    stralloc_zero(&line);

    for(i = 0; i < nsel; i++) {
      stralloc_zero(&cell);

      if(sel[i] == C_PID)
        cat_num(&cell, (int64)pid);
      else
        cat_col(&cell, sel[i], &p, &x);

      put_cell(&line, sel[i], cell.s, cell.len, i == nsel - 1);
    }

    if(!nkey) {
      buffer_put(o, line.s, line.len);
      buffer_putnlflush(o);
      continue;
    }

    if(nrows == arows) {
      size_t a = arows ? arows * 2 : 256;
      struct row* n = alloc_re(rows, a * sizeof(*n));

      if(!n)
        break;

      rows = n;
      arows = a;
    }

    rows[nrows].off = text.len;
    rows[nrows].len = line.len;
    stralloc_catb(&text, line.s, line.len);

    for(i = 0; i < nkey; i++) {
      rows[nrows].k[i].n = 0;
      rows[nrows].k[i].off = text.len;

      if(!sort_value(key[i].id, &p, &x, pid, &rows[nrows].k[i].n))
        cat_col(&text, key[i].id, &p, &x);

      rows[nrows].k[i].len = text.len - rows[nrows].k[i].off;
    }

    nrows++;
  }

  row_sort(rows, nrows, key, nkey, text.s);

  for(r = 0; r < nrows; r++) {
    buffer_put(o, text.s + rows[r].off, rows[r].len);
    buffer_putnlflush(o);
  }

  closedir(d);
  stralloc_free(&p.comm);
  stralloc_free(&p.cmd);
  stralloc_free(&me.comm);
  stralloc_free(&me.cmd);
  stralloc_free(&x.name);
  stralloc_free(&sa);
  stralloc_free(&cell);
  stralloc_free(&line);
  stralloc_free(&text);
  alloc_free(rows);
  stralloc_free(&fmt);
  return 0;
}

#endif /* BUILTIN_PS */
