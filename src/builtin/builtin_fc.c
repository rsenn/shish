#include "builtin_config.h"

#if BUILTIN_FC && BUILTIN_HISTORY

#include "../builtin.h"
#include "../exec.h"
#include "../fdtable.h"
#include "../history.h"
#include "../var.h"
#include "../../lib/alloc.h"
#include "../../lib/buffer.h"
#include "../../lib/byte.h"
#include "../../lib/fmt.h"
#include "../../lib/open.h"
#include "../../lib/scan.h"
#include "../../lib/str.h"
#include "../../lib/stralloc.h"
#include <unistd.h>

const char help_fc[] = "    List, or edit and re-execute, commands of the history.\n"
                       "\n"
                       "    fc [-r] [-e editor] [first [last]]   edit the commands, then run them\n"
                       "    fc -l [-nr] [first [last]]           list the commands\n"
                       "    fc -s [old=new] [first]              run a command again, no editor\n"
                       "\n"
                       "    -e editor       editor to use (default $FCEDIT, else ed); '-e -' is -s\n"
                       "    -l              list instead of edit\n"
                       "    -n              no command numbers when listing\n"
                       "    -r              reverse the order\n"
                       "    -s              run again without an editor\n"
                       "    first, last     a number, -N (N commands back) or a string (newest command\n"
                       "                    starting with it); default: the previous 16 commands\n"
                       "                    when listing, the previous command otherwise\n";

/* the whole history, oldest first: NUL-terminated entries in one buffer, numbered from 1 */
struct fc_hist {
  stralloc text;
  const char** cmd; /* cmd[i] = entry i + 1 */
  int n;
};

static void
fc_add(struct fc_hist* h, const char* s, size_t len) {
  stralloc_catb(&h->text, s, len);
  stralloc_0(&h->text);
  h->n++;
}

static int
fc_load(struct fc_hist* h) {
  size_t pos = 0, off = 0, len;
  const char* line;
  stralloc d = {0, 0, 0};
  unsigned int i;
  int k;

  h->text.s = NULL;
  h->text.len = h->text.a = 0;
  h->n = 0;

  while(history_file_next(&pos, &line, &len)) {
    history_decode(line, len, &d);
    fc_add(h, d.s, d.len);
  }

  stralloc_free(&d);

  for(i = 0; i < history_session_count; i++) {
    const char* s = history_session[(history_session_head + i) % history_session_cap];

    fc_add(h, s, str_len(s));
  }

  if(!(h->cmd = alloc((h->n + 1) * sizeof(char*))))
    return -1;

  for(k = 0; k < h->n; k++) {
    h->cmd[k] = h->text.s + off;
    off += str_len(h->text.s + off) + 1;
  }

  return 0;
}

/* the entry s names: -1 out of range, -2 no command starts with s; clamp: a number outside the
 * list means its oldest or newest entry */
static int
fc_find(struct fc_hist* h, int ncmd, const char* s, int clamp) {
  unsigned long m;
  long idx;
  int i;

  if(*s == '-' && s[1] >= '0' && s[1] <= '9' && scan_ulong(s + 1, &m) == str_len(s + 1))
    idx = (long)ncmd - (long)m;
  else if(*s == '+' ? (s[1] >= '0' && s[1] <= '9' && scan_ulong(s + 1, &m) == str_len(s + 1))
                    : (*s >= '0' && *s <= '9' && scan_ulong(s, &m) == str_len(s)))
    idx = (long)m - 1;
  else {
    for(i = ncmd - 1; i >= 0; i--)
      if(!str_diffn(h->cmd[i], s, str_len(s)))
        return i;

    return -2;
  }

  if(idx < 0 || idx >= ncmd)
    return clamp && ncmd ? (idx < 0 ? 0 : ncmd - 1) : -1;

  return (int)idx;
}

/* old -> new once in each line of src, appended to out */
static void
fc_subst(stralloc* out, const char* src, const char* old, size_t oldlen, const char* nw, size_t newlen) {
  size_t p, n = str_len(src);

  for(p = 0; oldlen && p + oldlen <= n; p++) {
    if(!byte_diff(src + p, oldlen, old)) {
      stralloc_catb(out, src, p);
      stralloc_catb(out, nw, newlen);
      stralloc_catb(out, src + p + oldlen, n - p - oldlen);
      return;
    }
  }

  stralloc_catb(out, src, n);
}

static void
fc_list(struct fc_hist* h, int lo, int hi, int rev, int nonum) {
  int i;

  for(i = rev ? hi : lo; rev ? i >= lo : i <= hi; i += rev ? -1 : 1) {
    const char* s = h->cmd[i];
    char num[FMT_ULONG];

    if(!nonum)
      buffer_put(fd_out->w, num, fmt_ulong(num, (unsigned long)i + 1));

    buffer_putc(fd_out->w, '\t');

    for(;;) {
      size_t l = str_chr(s, '\n');

      buffer_put(fd_out->w, s, l);
      buffer_putc(fd_out->w, '\n');

      if(!s[l])
        break;

      buffer_putc(fd_out->w, '\t');
      s += l + 1;
    }
  }

  buffer_flush(fd_out->w);
}

/* the commands in an editor: text -> temp file -> editor -> *text again; exit status of the editor */
static int
fc_edit(char* argv[], stralloc* text, const char* editor) {
  stralloc path = {0, 0, 0};
  char pid[FMT_ULONG];
  struct command cmd;
  char* v[3];
  int fd, ret;

  stralloc_cats(&path, var_vdefault("TMPDIR", "/tmp", NULL));
  stralloc_cats(&path, "/fc");
  stralloc_catb(&path, pid, fmt_ulong(pid, (unsigned long)getpid()));
  stralloc_nul(&path);

  if((fd = open_excl(path.s)) == -1) {
    builtin_error(argv, path.s);
    stralloc_free(&path);
    return 1;
  }

  ret = write(fd, text->s, text->len) == (ssize_t)text->len ? 0 : 1;
  close(fd);

  if(ret) {
    builtin_error(argv, path.s);
  } else {
    v[0] = (char*)editor;
    v[1] = path.s;
    v[2] = NULL;
    buffer_flush(fd_out->w);
    cmd = exec_hash(v[0], 0);

    if(cmd.ptr) {
      ret = exec_command(&cmd, 2, v, 0);
    } else {
      builtin_errmsg(argv, v[0], "command not found");
      ret = 127;
    }

    if(!ret) {
      stralloc_zero(text);

      if(openreadclose(path.s, text, 4096) < 0) {
        builtin_error(argv, path.s);
        ret = 1;
      }
    }
  }

  unlink(path.s);
  stralloc_free(&path);
  return ret;
}

/* list, or edit and re-execute, commands of the history (POSIX fc)
 * ----------------------------------------------------------------------- */
int
builtin_fc(int argc, char* argv[]) {
  int i, j, list = 0, nonum = 0, rev = 0, sub = 0;
  const char *editor = NULL, *old = NULL, *nw = NULL, *first = NULL, *last = NULL;
  size_t oldlen = 0;
  struct fc_hist h;
  stralloc text = {0, 0, 0};
  int ncmd, self, lo, hi, clamp, ret = 0;

  (void)argc;

  for(i = 1; argv[i]; i++) {
    const char* a = argv[i];

    if(a[0] != '-' || !a[1] || (a[1] >= '0' && a[1] <= '9'))
      break;

    if(a[1] == '-' && !a[2]) {
      i++;
      break;
    }

    for(j = 1; a[j]; j++) {
      switch(a[j]) {
        case 'l': list = 1; break;
        case 'n': nonum = 1; break;
        case 'r': rev = 1; break;
        case 's': sub = 1; break;
        case 'e':
          editor = a[j + 1] ? a + j + 1 : argv[++i];

          if(!editor)
            return builtin_invopt(argv);

          if(!str_diff(editor, "-"))
            sub = 1;

          goto next;
        default: return builtin_invopt(argv);
      }
    }
  next:;
  }

  if(sub && list)
  {
    builtin_errmsg(argv, "-l", "cannot be combined with -s");
    return 1;
  }

  /* -s old=new: the first operand with an '=' */
  if(sub && argv[i] && str_chr(argv[i], '=') < str_len(argv[i])) {
    old = argv[i];
    oldlen = str_chr(old, '=');
    nw = old + oldlen + 1;
    i++;
  }

  first = argv[i];
  last = first ? argv[i + 1] : NULL;

  if(first && last && argv[i + 2])
  {
    builtin_errmsg(argv, argv[i + 2], "too many arguments");
    return 1;
  }

  if(sub && last)
  {
    builtin_errmsg(argv, (char*)last, "too many arguments");
    return 1;
  }

  if(fc_load(&h))
  {
    builtin_error(argv, "history");
    return 1;
  }

  /* the newest entry is this very command line when typed interactively: it is not "previous" */
  self = h.n > 0 && !str_diffn(h.cmd[h.n - 1], "fc", 2) && (!h.cmd[h.n - 1][2] || h.cmd[h.n - 1][2] == ' ' || h.cmd[h.n - 1][2] == '\t');
  ncmd = h.n - self;

  if(!ncmd) {
    if(!list)
    {
      builtin_errmsg(argv, "history", "empty");
      ret = 1;
    }

    goto done;
  }

  clamp = list || last;
  lo = hi = ncmd - 1;

  if(first) {
    if((lo = fc_find(&h, ncmd, first, clamp)) < 0)
      goto notfound;

    hi = list ? ncmd - 1 : lo;
  } else if(list && !sub) {
    lo = ncmd > 16 ? ncmd - 16 : 0;
  }

  if(last && (hi = fc_find(&h, ncmd, last, clamp)) < 0) {
    first = last;
    lo = hi;
    goto notfound;
  }

  if(lo > hi) {
    int t = lo;

    lo = hi;
    hi = t;
    rev = !rev;
  }

  if(list) {
    fc_list(&h, lo, hi, rev, nonum);
    goto done;
  }

  /* the commands, one per line; fc's own command line leaves the history */
  for(i = rev ? hi : lo; rev ? i >= lo : i <= hi; i += rev ? -1 : 1) {
    if(sub && old)
      fc_subst(&text, h.cmd[i], old, oldlen, nw, str_len(nw));
    else
      stralloc_cats(&text, h.cmd[i]);

    stralloc_catc(&text, '\n');
  }

  if(self)
    history_pop();

  if(!sub && (ret = fc_edit(argv, &text, editor ? editor : var_vdefault("FCEDIT", "", NULL)[0] ? var_vdefault("FCEDIT", "", NULL) : "ed")))
    goto done;

  while(text.len && text.s[text.len - 1] == '\n')
    text.len--;

  if(!text.len)
    goto done;

  history_add(text.s, text.len);
  stralloc_0(&text);

  {
    char* ev[3] = {"eval", text.s, NULL};

    ret = builtin_eval(2, ev);
  }

  goto done;

notfound:
  builtin_errmsg(argv, (char*)first, "no such command in the history");
  ret = 1;

done:
  stralloc_free(&text);
  stralloc_free(&h.text);
  alloc_free(h.cmd);
  return ret;
}
#endif /* BUILTIN_FC && BUILTIN_HISTORY */
