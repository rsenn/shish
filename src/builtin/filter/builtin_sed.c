#include "builtin_config.h"

#if BUILTIN_SED

#include "../../../lib/byte.h"
#include "../../../lib/str.h"
#include "../../../lib/alloc.h"
#include "../../../lib/stralloc.h"
#include "../../../lib/open.h"
<<<<<<< HEAD
#include "../../../lib/shell.h"
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../text/sed.h"
=======
#include "../../../lib/path.h"
#include "../../../lib/shell.h"
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../lib/fmt.h"
#include "../../../text/sed.h"
#include <stdio.h> /* rename() only */
#include <sys/stat.h>
#include <unistd.h>
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

const char help_sed[] = "    Stream editor: apply a script of editing commands to each line of\n"
                        "    input, writing the result to standard output.\n"
                        "\n"
                        "    -n              suppress the default output (only 'p' prints)\n"
                        "    -e script       add script (may be given more than once)\n"
                        "    -f file         add the script read from file\n"
<<<<<<< HEAD
=======
                        "    -i[suffix]      edit the files in place; with a suffix keep the original as file+suffix\n"
                        "                    (a '*' in the suffix stands for the file name: bak_* , bak/*)\n"
                        "    -s              treat the files as separate: line numbers and '$' restart per file\n"
                        "    --follow-symlinks  with -i, edit the file a symbolic link points to\n"
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
                        "    -E, -r          use Extended Regular Expressions (ERE)\n"
                        "    file            file(s) to edit; '-' or omitted means stdin\n"
                        "\n"
                        "    long options: --quiet -n, --silent -n, --expression=ARG -e,\n"
<<<<<<< HEAD
                        "                  --file=ARG -f, --regexp-extended -E, --regexp-extended -r\n";
=======
                        "                  --file=ARG -f, --regexp-extended -E, --regexp-extended -r,\n"
                        "                  --in-place[=suffix] -i, --separate -s\n";
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

/* w/s///w files: opened/truncated once up front, closed once at the
 * end (POSIX: "each wfile shall be created before processing
 * begins"); "/dev/stdout"/"/dev/stderr" alias the shell's own fds
 * instead of being reopened.
 * ----------------------------------------------------------------------- */
struct sed_wfile_rt {
  buffer b;
  char wbuf[512];
  int fd;
  int alias; /* 0 = own fd; 1 = fd_out->w; 2 = fd_err->w */
};

/* everything the callbacks (read/out/wfile/rfile) need, as one ctx
   shared by all of them -- text/sed.h hands the same pointer to each. */
struct sed_ctx {
  struct filter_in in;
  stralloc script, out; /* out: the result, when there is no sink (a chain) */
  unsigned flags;
<<<<<<< HEAD
  unsigned have_script : 1, autoprint_off : 1, ran : 1, sent : 1;
=======
  unsigned have_script : 1, autoprint_off : 1, ran : 1, sent : 1, inplace : 1, separate : 1, follow : 1;
  const char* suffix; /* -i: backup suffix, NULL: no backup */
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  int exit_status, ret;
  struct sed* prog;
  struct sed_state* st;
  struct sed_wfile_rt* wfiles;
  size_t nwfiles;
};

static int
sed_read_line(void* ctx, const char** sp, size_t* np, int* had_nl) {
  struct sed_ctx* c = ctx;
  ssize_t r = filter_in_line(&c->in, sp, had_nl);

  if(r < 0)
    return 0;

  *np = (size_t)r;
  return 1;
}

/* the result: straight to the sink, or collected for the chain */
static void
sed_out(void* ctx, const char* s, size_t n) {
  struct sed_ctx* c = ctx;

  if(c->in.sink)
    buffer_put(c->in.sink, s, n);
  else
    stralloc_catb(&c->out, s, n);
}

static void
sed_sink(void* out, const char* s, size_t n) {
  buffer_put(out, s, n);
}

static void
sed_rfile(void* ctx, const char* name) {
  struct sed_ctx* c = ctx;

  if(c->in.sink)
    filter_copy(name, sed_sink, c->in.sink); /* POSIX: a missing r file is silently ignored */
  else
    openreadclose(name,  &c->out, 4096);
}

static void
sed_wfile_out(void* ctx, size_t idx, const char* s, size_t n) {
  struct sed_ctx* c = ctx;
  struct sed_wfile_rt* w = &c->wfiles[idx];

  if(w->alias == 1)
    sed_out(c, s, n);
  else if(w->alias == 2)
    buffer_put(fd_err->w, s, n);
  else if(w->fd != -1)
    buffer_put(&w->b, s, n);
}

static int
sed_option(void* ctx, int ch) {
  struct sed_ctx* c = ctx;

  switch(ch) {
    case 'n': c->autoprint_off = 1; return 0;
<<<<<<< HEAD
=======
    case 's': c->separate = 1; return 0;
    case 'F': c->follow = 1; return 0;
    case 'i': c->inplace = 1; c->suffix = shell_optarg; return 0;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    case 'E':
    case 'r': c->flags |= SED_ERE; return 0;

    case 'e':
      if((c->have_script && !stralloc_catc(&c->script, '\n')) || !stralloc_cats(&c->script, shell_optarg))
        return -1;

      c->have_script = 1;
      return 0;

    case 'f':
      if(c->have_script && !stralloc_catc(&c->script, '\n'))
        return -1;

      if(openreadclose(shell_optarg, &c->script, 4096) <= 0) {
        c->in.err_arg = shell_optarg;
        c->in.err_msg = "cannot read script file";
        return -1;
      }

      c->have_script = 1;
      return 0;
  }

  return -1;
}

<<<<<<< HEAD
=======
static struct sed_state*
sed_state_make(struct sed_ctx* c) {
  return sed_state_new(c->prog, sed_read_line, sed_out, c->nwfiles ? sed_wfile_out : NULL, sed_rfile, c);
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
/* compiles the script; file operands and w/s///w targets (real fds) are valid
 * but not streamable (1), so a chain declines and the command runs on its own */
static int
sed_setup(void* ctx) {
  struct sed_ctx* c = ctx;
  int rc;

  if(!c->have_script) {
    if(!c->in.files) {
      c->in.err_arg = "";
      c->in.err_msg = "no script given";
      return -1;
    }

    stralloc_cats(&c->script, *c->in.files++);

    if(!*c->in.files)
      c->in.files = NULL;
  }

  if(c->autoprint_off)
    c->flags |= SED_NOAUTOPRINT;

  if((rc = sed_compile(&c->prog, c->script.s ? c->script.s : "", c->script.len, c->flags)) != SED_OK) {
    c->prog = NULL;
    c->in.err_arg = "script";
    c->in.err_msg = sed_error(rc);
    return -1;
  }

  c->nwfiles = sed_wfile_count(c->prog);

<<<<<<< HEAD
  if(!(c->st = sed_state_new(c->prog, sed_read_line, sed_out, c->nwfiles ? sed_wfile_out : NULL, sed_rfile, c))) {
=======
  if(!(c->st = sed_state_make(c))) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    c->in.err_arg = "";
    c->in.err_msg = "out of memory";
    return -1;
  }

<<<<<<< HEAD
  return c->in.files || c->nwfiles ? 1 : 0;
=======
  if(c->inplace || c->separate)
    c->in.each = 1;

  return c->in.files || c->nwfiles || c->inplace || c->separate ? 1 : 0;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
}

/* w/s///w files are created before any input is processed */
static void
sed_open_wfiles(struct sed_ctx* c) {
  size_t i;

  if(!c->nwfiles || !(c->wfiles = alloc(c->nwfiles * sizeof(*c->wfiles)))) {
    c->nwfiles = 0;
    return;
  }

  for(i = 0; i < c->nwfiles; i++) {
    struct sed_wfile_rt* w = &c->wfiles[i];
    const char* name = sed_wfile_name(c->prog, i);

    byte_zero(w, sizeof(*w));
    w->fd = -1;

    if(!str_diff(name, "/dev/stdout"))
      w->alias = 1;
    else if(!str_diff(name, "/dev/stderr"))
      w->alias = 2;
    else if((w->fd = open_trunc(name)) == -1) {
      builtin_error(c->in.errargv, (char*)name);
      c->ret = 2;
    } else
      buffer_init(&w->b, &buffer_op_write, w->fd, w->wbuf, sizeof(w->wbuf));
  }
}

/* runs the script to completion on the first call (sed's control flow is not
 * resumable). With a sink the result went straight there; in a chain it is
 * handed out as one unit. */
static int
sed_step(void* arg, const char** unit, size_t* len) {
  struct sed_ctx* c = arg;

  if(!c->ran) {
    c->ran = 1;
    sed_open_wfiles(c);
    sed_run(c->st, &c->exit_status);
  }

  if(c->sent || !c->out.len)
    return 0;

  c->sent = 1;
  *unit = c->out.s;
  *len = c->out.len;
  return 1;
}

<<<<<<< HEAD
=======
/* -i backup name: suffix appended to src, or with a '*' in it every '*' replaced by the file name;
 * a '/' in the result puts the backup in that directory below src's own */
static void
sed_backup_name(stralloc* bak, const char* src, const char* suffix) {
  const char* base = path_basename(src, str_len(src), 0);
  size_t dir = (size_t)(base - src);

  stralloc_catb(bak, src, dir);

  if(suffix[str_chr(suffix, '*')]) {
    for(; *suffix; suffix++)
      if(*suffix == '*')
        stralloc_cats(bak, base);
      else
        stralloc_catc(bak, *suffix);
  } else {
    stralloc_cats(bak, base);
    stralloc_cats(bak, suffix);
  }

  stralloc_nul(bak);
}

/* --follow-symlinks: *out = the file src's chain of symbolic links ends at; 0 if src is no link */
static int
sed_follow(stralloc* out, const char* src) {
#if !WINDOWS_NATIVE
  stralloc t;
  int n, r = 0;

  stralloc_init(&t);

  for(n = 0; n < 40 && path_readlink(src, &t) > 0; n++) {
    out->len = 0;

    if(t.s[0] != '/')
      stralloc_catb(out, src, (size_t)(path_basename(src, str_len(src), 0) - src));

    stralloc_catb(out, t.s, t.len);
    stralloc_nul(out);
    src = out->s;
    r = 1;
  }

  stralloc_free(&t);
  return r;
#else
  return 0;
#endif
}

/* -s without -i: one operand (or stdin) through a fresh sed state onto the sink */
static int
sed_separate(struct sed_ctx* c, const char* src) {
  char* one[2];

  if(c->ran) {
    sed_state_free(c->st);

    if(!(c->st = sed_state_make(c)))
      return 1;
  } else {
    c->ran = 1;
    sed_open_wfiles(c);
  }

  one[0] = (char*)src;
  one[1] = NULL;
  c->in.files = src ? one : NULL;
  c->in.i = c->in.done_any = 0;
  sed_run(c->st, &c->exit_status);
  filter_in_close(&c->in);
  return c->in.had_error;
}

/* -i: one operand through a fresh sed state (line numbers and "$" are per file) into
 * file + ".sedtmp<pid>", which then replaces it. The original keeps its mode. */
static int
sed_each(void* ctx, const char* src) {
  struct sed_ctx* c = ctx;
  char* one[2];
  char obuf[4096], pid[FMT_ULONG];
  stralloc tmp, bak, lnk;
  struct stat st;
  buffer ob;
  int fd, bad = 1;

  if(!c->inplace)
    return sed_separate(c, src);

  stralloc_init(&lnk);
  stralloc_init(&tmp);
  stralloc_init(&bak);

  if(!src) {
    builtin_errmsg(c->in.errargv, "no input files", NULL);
    goto out;
  }

  if(c->follow && sed_follow(&lnk, src))
    src = lnk.s;

  if(stat(src, &st) == -1) {
    builtin_error(c->in.errargv, (char*)src);
    goto out;
  }

  if(!S_ISREG(st.st_mode)) {
    builtin_errmsg(c->in.errargv, (char*)src, "not a regular file");
    goto out;
  }

  stralloc_cats(&tmp, src);
  stralloc_cats(&tmp, ".sedtmp");
  stralloc_catb(&tmp, pid, fmt_ulong(pid, (unsigned long)getpid()));
  stralloc_nul(&tmp);

  if((fd = open_excl(tmp.s)) == -1) {
    builtin_error(c->in.errargv, tmp.s);
    goto out;
  }

  buffer_init(&ob, &buffer_op_write, fd, obuf, sizeof(obuf));

  if(c->ran) {
    sed_state_free(c->st);

    if(!(c->st = sed_state_make(c)))
      goto fail;
  } else {
    c->ran = 1;
    sed_open_wfiles(c);
  }

  one[0] = (char*)src;
  one[1] = NULL;
  c->in.files = one;
  c->in.i = c->in.done_any = 0;
  c->in.sink = &ob;
  sed_run(c->st, &c->exit_status);
  filter_in_close(&c->in);

  if(buffer_flush(&ob) == -1 || c->in.had_error) {
    if(!c->in.had_error)
      builtin_error(c->in.errargv, tmp.s);

    goto fail;
  }

#if !WINDOWS_NATIVE
  fchmod(fd, st.st_mode & 07777);
#endif

  if(c->suffix && *c->suffix) {
    sed_backup_name(&bak, src, c->suffix);

    if(rename(src, bak.s) == -1) {
      builtin_error(c->in.errargv, bak.s);
      goto fail;
    }
  }

  if(rename(tmp.s, src) == -1) {
    builtin_error(c->in.errargv, (char*)src);
    goto fail;
  }

  bad = 0;
  close(fd);
  goto out;

fail:
  close(fd);
  unlink(tmp.s);
out:
  stralloc_free(&tmp);
  stralloc_free(&bak);
  stralloc_free(&lnk);
  return bad;
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
static int
sed_status(void* arg) {
  struct sed_ctx* c = arg;

  if(c->ret || c->in.had_error)
    return 2;

  return c->exit_status;
}

static void
sed_finish(void* arg) {
  struct sed_ctx* c = arg;
  size_t i;

  if(c->st)
    sed_state_free(c->st);

  for(i = 0; i < c->nwfiles && c->wfiles; i++)
    if(c->wfiles[i].alias == 0 && c->wfiles[i].fd != -1) {
      buffer_flush(&c->wfiles[i].b);
      buffer_close(&c->wfiles[i].b);
    }

  alloc_free(c->wfiles);

  if(c->prog)
    sed_free(c->prog);

  stralloc_free(&c->script);
  stralloc_free(&c->out);
}

const struct filter_ops sed_ops = {
<<<<<<< HEAD
    .opts = "nEre:f:",
    .longopts = "quiet=n silent=n expression:=e file:=f regexp-extended=E regexp-extended=r",
=======
    .opts = "nEre:f:i::s",
    .longopts = "quiet=n silent=n expression:=e file:=f regexp-extended=E regexp-extended=r in-place?=i separate=s follow-symlinks=F",
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    .size = sizeof(struct sed_ctx),
    .option = sed_option,
    .setup = sed_setup,
    .step = sed_step,
<<<<<<< HEAD
=======
    .each = sed_each,
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    .status = sed_status,
    .finish = sed_finish,
    .err_status = 2,
};

FILTER_BUILTIN(sed)
#endif /* BUILTIN_SED */
