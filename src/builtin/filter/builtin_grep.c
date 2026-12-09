#include "builtin_config.h"

#if BUILTIN_GREP

#if USE_SYSTEM_REGEX
#include <regex.h>
#else
#include "../../../text/dfa.h"
#endif
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../term.h"
#include "../../../lib/fmt.h"
#include "../../../lib/shell.h"
#include "../../../lib/str.h"
#include "../../../lib/open.h"
#include "../../../lib/byte.h"
#include "../../../lib/alloc.h"
#include "../../../lib/stralloc.h"
<<<<<<< HEAD
=======
#include <dirent.h>
#include <sys/stat.h>
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

const char help_grep[] = "    Search files for patterns.\n"
                         "\n"
                         "    -E              use Extended Regular Expressions (ERE)\n"
                         "    -F              match fixed strings (newline separates several)\n"
                         "    -i              ignore case (ASCII)\n"
                         "    -v              select non-matching lines\n"
                         "    -x              select only lines that match as a whole\n"
                         "    -n              precede each line by its line number\n"
                         "    -e pattern      pattern to search for; may be given several times\n"
                         "    -f file         read patterns from file, one per line\n"
                         "    -h              never print file names in front of lines\n"
                         "    -m num          stop reading a file after num selected lines\n"
                         "    -l              print only the names of files with a match\n"
                         "    -o              print only the matched parts, one per line\n"
                         "    -w              match only whole words (does not retry a shorter match)\n"
                         "    -L              print only the names of files without a match\n"
                         "    -s              no messages about files that cannot be opened\n"
                         "    -q              quiet (exit 0 on match, no output)\n"
                         "    -c              print a count of matching lines instead of the lines\n"
<<<<<<< HEAD
=======
                         "    -A num          print num lines of trailing context after each match\n"
                         "    -B num          print num lines of leading context before each match\n"
                         "    -C num          print num lines of context before and after each match\n"
                         "    -NUM            same as -C NUM\n"
                         "    -r              search directories recursively (symlinks only on the command line)\n"
                         "    -R              like -r, but follow every symlink\n"
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
                         "    pattern         regular expression pattern\n"
                         "    file            file to search; '-' or omitted means stdin\n"
                         "\n"
                         "    long options: --ignore-case -i, --invert-match -v, --count -c,\n"
                         "                  --line-number -n, --files-with-matches -l,\n"
                         "                  --files-without-match -L, --quiet -q, --silent -q,\n"
                         "                  --extended-regexp -E, --fixed-strings -F,\n"
                         "                  --regexp=ARG -e, --file=ARG -f, --word-regexp -w,\n"
                         "                  --line-regexp -x, --no-filename -h, --only-matching -o,\n"
<<<<<<< HEAD
                         "                  --no-messages -s, --max-count=ARG -m\n";
=======
                         "                  --no-messages -s, --max-count=ARG -m,\n"
                         "                  --recursive -r, --dereference-recursive -R,\n"
                         "                  --after-context=ARG -A, --before-context=ARG -B,\n"
                         "                  --context=ARG -C, --version\n";
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

/* one backend behind three names: compile, test one line, free */
#if USE_SYSTEM_REGEX
typedef regex_t grep_re;
#define RE_FREE(re) regfree(re)
#else
typedef struct dfa grep_re;
#define RE_FREE(re) dfa_free(re)
#endif

struct grep {
  struct filter_in in;
  grep_re re;
  unsigned invert : 1, show_lineno : 1, extended : 1, fixed : 1, quiet : 1, count : 1, multiple : 1, compiled : 1,
<<<<<<< HEAD
      had_match : 1, done : 1, pending : 1, whole : 1, icase : 1, list : 1, nolist : 1, only : 1, word : 1, nomsg : 1, haspat : 1, nofile : 1, hasmax : 1, closing : 1;
=======
      had_match : 1, done : 1, pending : 1, whole : 1, icase : 1, list : 1, nolist : 1, only : 1, word : 1, nomsg : 1, haspat : 1, nofile : 1, hasmax : 1, closing : 1, recurse : 1, deref : 1;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  unsigned long lineno, matches, maxsel, nsel; /* -m: limit, selected so far in this file */
  const char* fixed_pat; /* -F: the pattern operand, '\n'-separated strings */
  char* joined_pat;      /* several -e patterns as one regular expression */
  char* whole_pat;       /* -x: the pattern wrapped in ^( )$ */
  const char* name;      /* -c, -L: the operand the count in progress belongs to */
  stralloc epat;         /* -e: the patterns, '\n'-separated */
  stralloc out;          /* prefixes + line, when a line cannot go out as it lies */
<<<<<<< HEAD
=======
  unsigned long after_n, before_n, ctx_n; /* -A, -B, -C: wanted lines */
  unsigned long after, nbefore, lastout;  /* context still owed, queued lines, last line number printed */
  stralloc before;                        /* the queued leading-context lines, formatted */
  unsigned hasa : 1, hasb : 1, hasc : 1, ctxon : 1, printed : 1, newgrp : 1, /* -A/-B/-C given; context active; "--" owed */
      lastdig : 1; /* the last option character was a digit: -NUM */
  stralloc names;        /* -r: the expanded file names, NUL-separated */
  char** paths;          /* -r: pointers into names, NULL-terminated */
  unsigned dirs : 1, dflt : 1; /* -r: an operand was a directory; no operand, "." implied */
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
};

/* -i: byte_equal() ignoring ASCII case */
static int
grep_equal_i(const char* a, const char* b, size_t n) {
  for(; n; n--, a++, b++) {
    int x = (unsigned char)*a, y = (unsigned char)*b;

    if(x >= 'A' && x <= 'Z')
      x += 'a' - 'A';

    if(y >= 'A' && y <= 'Z')
      y += 'a' - 'A';

    if(x != y)
      return 0;
  }

  return 1;
}

/* -F: does any '\n'-separated string of the pattern occur in line? "" matches everything */
static int
grep_test_fixed(const char* pat, const char* line, size_t len, int whole, int icase) {
  for(;;) {
    size_t n = str_chr(pat, '\n'), i;

    if(whole) {
      if(n == len && (icase ? grep_equal_i(line, pat, n) : byte_equal(line, n, pat)))
        return 1;
    } else if(n <= len)
      for(i = 0; i + n <= len; i++)
        if(icase ? grep_equal_i(line + i, pat, n) : byte_equal(line + i, n, pat))
          return 1;

    if(!pat[n])
      return 0;

    pat += n + 1;
  }
}

/* leftmost-longest match at or after from: 1 and *st, *en, or 0 */
static int
grep_find(struct grep* g, const char* line, size_t len, size_t from, size_t* st, size_t* en) {
  if(g->fixed) {
    size_t i;

    for(i = from; i <= len; i++) {
      const char* pat = g->fixed_pat;
      int hit = 0;
      size_t best = 0;

      for(;;) {
        size_t n = str_chr(pat, '\n');

        if(n <= len - i && (!hit || n > best) && (g->icase ? grep_equal_i(line + i, pat, n) : byte_equal(line + i, n, pat)))
          hit = 1, best = n;

        if(!pat[n])
          break;

        pat += n + 1;
      }

      if(hit) {
        *st = i;
        *en = i + best;
        return 1;
      }
    }

    return 0;
  }

#if USE_SYSTEM_REGEX
  {
    char* z = alloc(len + 1);
    regmatch_t pm;
    int m;

    byte_copy(z, len, line);
    z[len] = '\0';
    m = regexec(&g->re, z + from, 1, &pm, from ? REG_NOTBOL : 0) == 0;
    alloc_free(z);

    if(m) {
      *st = from + (size_t)pm.rm_so;
      *en = from + (size_t)pm.rm_eo;
    }

    return m;
  }
#else
  {
    struct dfa_span m;

    if(!dfa_search(&g->re, line, len, from, &m))
      return 0;

    *st = m.start;
    *en = m.end;
    return 1;
  }
#endif
}

static int
grep_wordch(int c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* -w: the next match at or after from with no word character on either side */
static int
grep_find_word(struct grep* g, const char* line, size_t len, size_t from, size_t* st, size_t* en) {
  while(from <= len && grep_find(g, line, len, from, st, en)) {
    if((!*st || !grep_wordch((unsigned char)line[*st - 1])) && (*en == len || !grep_wordch((unsigned char)line[*en])))
      return 1;

    from = *st + 1;
  }

  return 0;
}

static int
grep_test(struct grep* g, const char* line, size_t len) {
  if(g->haspat && !g->epat.len)
    return 0; /* -f with an empty file: no pattern, no match */

  if(g->word && !g->whole) {
    size_t st, en;

    return grep_find_word(g, line, len, 0, &st, &en);
  }

  if(g->fixed)
    return grep_test_fixed(g->fixed_pat, line, len, g->whole, g->icase);

#if USE_SYSTEM_REGEX
  char* z = alloc(len + 1);
  int m;

  byte_copy(z, len, line);
  z[len] = '\0';
  m = regexec(&g->re, z, 0, NULL, 0) == 0;
  alloc_free(z);
  return m;
#else
  return dfa_test(&g->re, line, len) != 0;
#endif
}

/* the operand's name as grep shows it: "-" is the standard input */
static const char*
grep_name(struct filter_in* in) {
  const char* name = filter_in_name(in);

  return name[0] == '-' && !name[1] ? "(standard input)" : name;
}

/* -c: "count" or "file:count" for the operand just finished */
static void
grep_count_line(struct grep* g) {
  char lbuf[FMT_ULONG];

  g->out.len = 0;

  if(g->multiple) {
    stralloc_cats(&g->out, g->name[0] == '-' && !g->name[1] ? "(standard input)" : g->name);
    stralloc_catc(&g->out, ':');
  }

  stralloc_catb(&g->out, lbuf, fmt_ulong(lbuf, g->matches));
  stralloc_catc(&g->out, '\n');
  g->matches = 0;
  g->pending = 0;
}

/* -L: the name of the operand just finished, if nothing in it matched */
static int
grep_unmatched_line(struct grep* g) {
  int none = !g->matches;

  g->out.len = 0;

  if(none) {
    stralloc_cats(&g->out, g->name[0] == '-' && !g->name[1] ? "(standard input)" : g->name);
    stralloc_catc(&g->out, '\n');
  }

  g->matches = 0;
  g->pending = 0;
  return none;
}

/* is the line selected (-v applied)? */
static int
grep_select(struct grep* g, const char* line, size_t len) {
  return grep_test(g, line, len) != (g->invert != 0);
}

<<<<<<< HEAD
=======
/* appends one output line to dst: [file sep][lineno sep]text\n, sep ':' for a selected line, '-' for context */
static void
grep_fmt(struct grep* g, int sep, unsigned long lineno, const char* line, size_t len, stralloc* dst) {
  if(g->multiple) {
    stralloc_cats(dst, grep_name(&g->in));
    stralloc_catc(dst, sep);
  }

  if(g->show_lineno) {
    char lbuf[FMT_ULONG];

    stralloc_catb(dst, lbuf, fmt_ulong(lbuf, lineno));
    stralloc_catc(dst, sep);
  }

  stralloc_catb(dst, line, len);
  stralloc_catc(dst, '\n');
}

/* -A/-B/-C: a new file starts afresh, but a "--" separates it from what was printed before */
static void
grep_ctx_newfile(struct grep* g) {
  g->after = g->nbefore = g->before.len = 0;
  g->newgrp = 1;
}

/* -A/-B/-C: the selected line (number lineno) opens a group; out gets "--" if it does not
 * continue the last one, then the queued leading context */
static void
grep_ctx_open(struct grep* g, unsigned long lineno) {
  unsigned long first = lineno - g->nbefore;

  if(g->printed && (g->newgrp || first != g->lastout + 1))
    stralloc_cats(&g->out, "--\n");

  stralloc_catb(&g->out, g->before.s, g->before.len);
  g->before.len = g->nbefore = 0;
  g->printed = 1;
  g->newgrp = 0;
  g->lastout = lineno;
  g->after = g->after_n;
}

/* -A/-B/-C: a line that was not selected is trailing context, or queued as leading context.
 * 1 when out holds the line to print now */
static int
grep_ctx_skip(struct grep* g, const char* line, size_t len) {
  unsigned long lineno = g->lineno - 1;

  if(g->after) {
    g->after--;
    g->lastout = lineno;
    g->out.len = 0;
    grep_fmt(g, '-', lineno, line, len, &g->out);
    return 1;
  }

  if(g->before_n) {
    grep_fmt(g, '-', lineno, line, len, &g->before);

    if(++g->nbefore > g->before_n) {
      size_t n = byte_chr(g->before.s, g->before.len, '\n') + 1;

      byte_copy(g->before.s, g->before.len - n, g->before.s + n);
      g->before.len -= n;
      g->nbefore--;
    }
  }

  return 0;
}

/* filter_in_line(), but an operand without a byte is reported as -2 (keepempty) */
static ssize_t
grep_line(struct grep* g, const char** line, int* had_nl) {
  const char* p;

  if(filter_in_peek(&g->in, &p) == 0 && g->in.empty)
    return -2;

  return filter_in_line(&g->in, line, had_nl);
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
/* pulls lines (across operands) until one is selected and hands it out, with the
 * "file:"/"N:" prefixes when asked for. A bare line that ends in a newline inside
 * the input buffer goes out in place, newline included. -c yields one count per
 * operand (out when the next operand's first line arrives, or at the end); -q
 * stops at the first match. */
static int
grep_step(void* arg, const char** sp, size_t* np) {
  struct grep* g = arg;
  const char* line;
  int had_nl;
  ssize_t r;

<<<<<<< HEAD
  /* -m reached its limit on the line handed out last time: on to the next file */
  if(g->closing) {
=======
  /* -m reached its limit on the line handed out last time: on to the next file,
   * unless trailing context is still owed */
  if(g->closing && !(g->ctxon && g->after)) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    g->closing = 0;
    filter_in_close(&g->in);
  }

<<<<<<< HEAD
  while(!g->done && (r = filter_in_line(&g->in, &line, &had_nl)) >= 0) {
    size_t len = (size_t)r, full = len;
    int due = 0;
=======
  while(!g->done && (r = grep_line(g, &line, &had_nl)) != -1) {
    size_t len = r < 0 ? 0 : (size_t)r, full = len;
    int due = 0, sel;
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

    if(g->in.newfile) {
      g->in.newfile = 0;

      if(g->count && g->pending) {
        grep_count_line(g);
        due = 1;
      } else if(g->nolist && g->pending) {
        due = grep_unmatched_line(g);
      }

      g->lineno = 1;
      g->nsel = 0;
<<<<<<< HEAD
=======
      grep_ctx_newfile(g);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      g->name = filter_in_name(&g->in);
      g->pending = 1;
    }

<<<<<<< HEAD
=======
    /* an empty operand has no line: it only owes its count / name */
    if(r == -2) {
      filter_in_close(&g->in);

      if(due) {
        *sp = g->out.s;
        *np = g->out.len;
        return 1;
      }

      continue;
    }

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    if(len > 0 && line[len - 1] == '\r')
      len--;

    g->lineno++;

<<<<<<< HEAD
    if(grep_select(g, line, len)) {
=======
    /* -m reached: the next selected line, or the end of the context, ends the file */
    if(g->closing && (grep_select(g, line, len) || !g->after)) {
      g->closing = 0;
      filter_in_close(&g->in);
      continue;
    }

    if((sel = grep_select(g, line, len))) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
      g->had_match = 1;

      if(g->nolist) {
        g->matches = 1;
        filter_in_close(&g->in); /* this file is not listed: on to the next */

        if(due) {
          *sp = g->out.s;
          *np = g->out.len;
          return 1;
        }

        continue;
      }

      if(g->list && !g->quiet) {
        g->out.len = 0;
        stralloc_cats(&g->out, grep_name(&g->in));
        stralloc_catc(&g->out, '\n');
        filter_in_close(&g->in); /* one name per file: on to the next */
        *sp = g->out.s;
        *np = g->out.len;
        return 1;
      }

      if(g->quiet) {
        g->done = 1;
        return 0;
      }

      if(g->hasmax && ++g->nsel >= g->maxsel)
        g->closing = 1;

      if(g->count) {
        g->matches++;

        if(g->closing) {
          g->closing = 0;
          filter_in_close(&g->in);
        }
      } else if(g->only) {
        size_t st, en, from = 0;

        g->out.len = 0;

        while(from <= len && (g->word && !g->whole ? grep_find_word(g, line, len, from, &st, &en) : grep_find(g, line, len, from, &st, &en))) {
          if(en > st) {
            if(g->multiple) {
              stralloc_cats(&g->out, grep_name(&g->in));
              stralloc_catc(&g->out, ':');
            }

            if(g->show_lineno) {
              char lbuf[FMT_ULONG];

              stralloc_catb(&g->out, lbuf, fmt_ulong(lbuf, g->lineno - 1));
              stralloc_catc(&g->out, ':');
            }

            stralloc_catb(&g->out, line + st, en - st);
            stralloc_catc(&g->out, '\n');
          }

          from = en > st ? en : en + 1;
        }

        if(g->out.len) {
          *sp = g->out.s;
          *np = g->out.len;
          return 1;
        }
      } else {
<<<<<<< HEAD
        if(!g->multiple && !g->show_lineno && had_nl && len == full && line != g->in.spill) {
=======
        if(!g->ctxon && !g->multiple && !g->show_lineno && had_nl && len == full && line != g->in.spill) {
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
          *sp = line;
          *np = len + 1; /* the newline is right behind it */
          return 1;
        }

        g->out.len = 0;

<<<<<<< HEAD
        if(g->multiple) {
          stralloc_cats(&g->out, grep_name(&g->in));
          stralloc_catc(&g->out, ':');
        }

        if(g->show_lineno) {
          char lbuf[FMT_ULONG];

          stralloc_catb(&g->out, lbuf, fmt_ulong(lbuf, g->lineno - 1));
          stralloc_catc(&g->out, ':');
        }

        stralloc_catb(&g->out, line, len);
        stralloc_catc(&g->out, '\n');
=======
        if(g->ctxon)
          grep_ctx_open(g, g->lineno - 1);

        grep_fmt(g, ':', g->lineno - 1, line, len, &g->out);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
        *sp = g->out.s;
        *np = g->out.len;
        return 1;
      }
    }

    if(due) {
      *sp = g->out.s;
      *np = g->out.len;
      return 1;
    }
<<<<<<< HEAD
=======

    if(g->ctxon && !sel && grep_ctx_skip(g, line, len)) {
      *sp = g->out.s;
      *np = g->out.len;
      return 1;
    }
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  }

  /* end of input: -c owes the last operand's count */
  if(g->count && g->pending && !g->quiet) {
    grep_count_line(g);
    *sp = g->out.s;
    *np = g->out.len;
    return 1;
  }

  if(g->nolist && g->pending && !g->quiet && grep_unmatched_line(g)) {
    *sp = g->out.s;
    *np = g->out.len;
    return 1;
  }

  return 0;
}

<<<<<<< HEAD
=======
/* -r: append path, or every regular file below it, to g->names. top: a command-line
 * operand, whose symlink is followed even by -r */
static void
grep_walk(struct grep* g, const char* path, int top) {
  struct stat st;

  if((top || g->deref ? stat(path, &st) : lstat(path, &st)) == -1) {
    if(top)
      goto add; /* the open reports it */

    return;
  }

  if(S_ISDIR(st.st_mode)) {
    struct dirent* e;
    DIR* d = opendir(path);
    stralloc sub;
    size_t n = str_len(path);

    if(!d) {
      if(!g->in.silent)
        builtin_error(g->in.errargv, (char*)path);

      g->in.had_error = 1;
      return;
    }

    g->dirs = 1;
    stralloc_init(&sub);

    while((e = readdir(d))) {
      if(e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2])))
        continue;

      sub.len = 0;

      if(!(top && g->dflt)) { /* the default "." is not shown */
        stralloc_catb(&sub, path, n);

        if(n && path[n - 1] != '/')
          stralloc_catc(&sub, '/');
      }

      stralloc_cats(&sub, e->d_name);
      stralloc_nul(&sub);
      grep_walk(g, sub.s, 0);
    }

    stralloc_free(&sub);
    closedir(d);
    return;
  }

  if(!top && !S_ISREG(st.st_mode))
    return;

add:
  stralloc_cats(&g->names, path);
  stralloc_catc(&g->names, '\0');
}

/* -r: replace the operand list with the expanded one; no operand means "." */
static int
grep_expand(struct grep* g) {
  static char* dot[] = {".", NULL};
  char** f = g->in.files ? g->in.files : dot;

  g->dflt = !g->in.files;
  size_t i, n = 0;
  const char* p;

  for(; *f; f++)
    if(**f == '-' && !(*f)[1]) {
      stralloc_cats(&g->names, "-");
      stralloc_catc(&g->names, '\0');
    } else
      grep_walk(g, *f, 1);

  for(i = 0; i < g->names.len; i++)
    if(!g->names.s[i])
      n++;

  if(!(g->paths = alloc((n + 1) * sizeof(char*))))
    return -1;

  for(i = n = 0, p = g->names.s; i < g->names.len; p = g->names.s + ++i) {
    g->paths[n++] = (char*)p;
    i += str_len(p);
  }

  g->paths[n] = NULL;
  g->in.files = g->paths;
  return 0;
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
static int
grep_option(void* ctx, int c) {
  struct grep* g = ctx;

<<<<<<< HEAD
=======
  if(c < '0' || c > '9')
    g->lastdig = 0;

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  switch(c) {
    case 'E': g->extended = 1; return 0;
    case 'F': g->fixed = 1; return 0;
    case 'e':
      g->haspat = 1;

      if(g->epat.len)
        stralloc_catc(&g->epat, '\n');

      stralloc_cats(&g->epat, shell_optarg);
      return 0;

    case 'f': {
      size_t before = g->epat.len;

      if(before)
        stralloc_catc(&g->epat, '\n');

      if(openreadclose(shell_optarg, &g->epat, 4096) <= 0) {
        g->in.err_arg = shell_optarg;
        g->in.err_msg = "cannot read pattern file";
        return -1;
      }

      /* a trailing newline ends the last pattern, it does not start another */
      if(g->epat.len > before && g->epat.s[g->epat.len - 1] == '\n')
        g->epat.len--;
      else if(g->epat.len == before + 1 && before)
        g->epat.len--; /* empty file after other patterns: drop the separator */

      g->haspat = 1;
      return 0;
    }

    case 'h': g->nofile = 1; return 0;

<<<<<<< HEAD
=======
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
    case '8':
    case '9':
      g->ctx_n = (g->lastdig && shell_optofs > 1 ? g->ctx_n * 10 : 0) + (unsigned long)(c - '0');
      g->hasc = g->lastdig = 1;
      return 0;

    case 'A':
    case 'B':
    case 'C': {
      unsigned long n;

      if(filter_opt_count(shell_optarg, &n) < 0) {
        g->in.err_arg = shell_optarg;
        g->in.err_msg = "invalid context length argument";
        return -1;
      }

      if(c == 'A')
        g->after_n = n, g->hasa = 1;
      else if(c == 'B')
        g->before_n = n, g->hasb = 1;
      else
        g->ctx_n = n, g->hasc = 1;

      return 0;
    }
    case 'r': g->recurse = 1; return 0;
    case 'R': g->recurse = g->deref = 1; return 0;

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    case 'm':
      g->hasmax = 1;

      if(filter_opt_count(shell_optarg, &g->maxsel) < 0) {
        g->in.err_arg = shell_optarg;
        g->in.err_msg = "invalid maximum count";
        return -1;
      }

      return 0;

    case 'l': g->list = 1; return 0;
    case 'o': g->only = 1; return 0;
    case 'w': g->word = 1; return 0;
    case 'L': g->nolist = 1; g->count = 0; return 0;
    case 's': g->nomsg = 1; return 0;
    case 'i': g->icase = 1; return 0;
    case 'v': g->invert = 1; return 0;
    case 'x': g->whole = 1; return 0;
    case 'n': g->show_lineno = 1; return 0;
    case 'q': g->quiet = 1; return 0;
    case 'c': g->count = !g->nolist; return 0;
    default: return -1;
  }
}

<<<<<<< HEAD
=======
/* expands -r operands, then: do file names go in front of the lines? */
static int
grep_multiple(struct grep* g) {
  if(g->recurse && grep_expand(g) < 0)
    return 0;

  return !g->nofile && (g->dirs || (g->in.files && g->in.files[0] && g->in.files[1]));
}

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
/* takes the pattern off the operands and compiles it */
static int
grep_setup(void* ctx) {
  struct grep* g = ctx;
  const char* pattern;

<<<<<<< HEAD
  g->in.silent = g->nomsg; /* filter_in_init() cleared it after option() */
  g->done = g->hasmax && !g->maxsel; /* -m 0 selects nothing */

  if(g->haspat && !g->epat.len) {
    g->multiple = g->in.files && g->in.files[0] && g->in.files[1] && !g->nofile;
=======
  g->in.keepempty = 1; /* an empty operand still owes its -c count / -L name */
  g->in.silent = g->nomsg; /* filter_in_init() cleared it after option() */
  g->done = g->hasmax && !g->maxsel; /* -m 0 selects nothing */

  if(g->hasc) {
    if(!g->hasa)
      g->after_n = g->ctx_n;

    if(!g->hasb)
      g->before_n = g->ctx_n;
  }

  /* context only goes with whole lines; -c -l -L -q -o print something else */
  g->ctxon = (g->hasa || g->hasb || g->hasc) && !g->count && !g->list && !g->nolist && !g->quiet && !g->only;

  if(g->haspat && !g->epat.len) {
    g->multiple = grep_multiple(g);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    g->lineno = 1;
    return 0;
  }

  if(g->haspat) {
    stralloc_nul(&g->epat);
    pattern = g->epat.s;
  } else {
    if(!g->in.files) {
      g->in.err_arg = "";
      g->in.err_msg = "no pattern given";
      return -1;
    }

    pattern = *g->in.files++;

    if(!*g->in.files)
      g->in.files = NULL;
  }

<<<<<<< HEAD
  g->multiple = g->in.files && g->in.files[0] && g->in.files[1] && !g->nofile;
=======
  g->multiple = grep_multiple(g);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
  g->lineno = 1;

  if(g->fixed) {
    g->fixed_pat = pattern;
    return 0;
  }

  /* several -e patterns: "a\nb" -> "a\|b" (BRE) or "a|b" (ERE) */
  if(str_chr(pattern, '\n')[pattern]) {
    stralloc j;
    size_t n;

    stralloc_init(&j);

    for(;;) {
      n = str_chr(pattern, '\n');
      stralloc_catb(&j, pattern, n);

      if(!pattern[n])
        break;

      stralloc_cats(&j, g->extended ? "|" : "\\|");
      pattern += n + 1;
    }

    stralloc_nul(&j);
    g->joined_pat = j.s;
    pattern = g->joined_pat;
  }

  /* -x: "^(pattern)$" -- "\\(" in a basic regular expression */
  if(g->whole) {
    stralloc w;

    stralloc_init(&w);
    stralloc_cats(&w, g->extended ? "^(" : "^\\(");
    stralloc_cats(&w, pattern);
    stralloc_cats(&w, g->extended ? ")$" : "\\)$");
    stralloc_nul(&w);
    g->whole_pat = w.s;
    pattern = g->whole_pat;
  }

#if USE_SYSTEM_REGEX
  if(regcomp(&g->re, pattern, (g->extended ? REG_EXTENDED : 0) | (g->icase ? REG_ICASE : 0)) != 0) {
#else
  if(dfa_compile(&g->re, pattern, str_len(pattern), (g->extended ? DFA_ERE : 0) | (g->icase ? DFA_ICASE : 0)) != DFA_OK) {
#endif
    g->in.err_arg = "";
    g->in.err_msg = "invalid regular expression";
    return -1;
  }

  g->compiled = 1;
  return 0;
}

static int
grep_status(void* ctx) {
  struct grep* g = ctx;

  /* an unreadable operand does not change 0/1 (tests/builtin-grep.sh) */
  return g->had_match ? 0 : 1;
}

static void
grep_finish(void* ctx) {
  struct grep* g = ctx;

  if(g->compiled)
    RE_FREE(&g->re);

  alloc_free(g->whole_pat);
  alloc_free(g->joined_pat);
  stralloc_free(&g->epat);
<<<<<<< HEAD
=======
  stralloc_free(&g->names);
  stralloc_free(&g->before);
  alloc_free(g->paths);
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa

  stralloc_free(&g->out);
}

const struct filter_ops grep_ops = {
<<<<<<< HEAD
    .opts = "EFe:f:hilLm:osvwxnqc",
    .longopts = "ignore-case=i invert-match=v count=c line-number=n files-with-matches=l files-without-match=L quiet=q silent=q extended-regexp=E fixed-strings=F regexp:=e file:=f word-regexp=w line-regexp=x no-filename=h only-matching=o no-messages=s max-count:=m",
=======
    .opts = "EFe:f:hilLm:osvwxnqcrRA:B:C:0123456789",
    .longopts = "ignore-case=i invert-match=v count=c line-number=n files-with-matches=l files-without-match=L quiet=q silent=q extended-regexp=E fixed-strings=F regexp:=e file:=f word-regexp=w line-regexp=x no-filename=h only-matching=o no-messages=s max-count:=m recursive=r dereference-recursive=R after-context:=A before-context:=B context:=C",
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
    .size = sizeof(struct grep),
    .option = grep_option,
    .setup = grep_setup,
    .step = grep_step,
    .status = grep_status,
    .finish = grep_finish,
    .err_status = 2,
};

FILTER_BUILTIN(grep)
#endif /* BUILTIN_GREP */
