#include "../builtin.h"
#include "../term.h"
#include "../tree.h"
#include "../prompt.h"
#include "../var.h"
#include "../job.h"
#include "../../lib/sig.h"
#include "../../lib/fmt.h"
#include "../expand.h"
#include "../parse.h"
#include "../source.h"
#include "../../lib/str.h"
#include "../../lib/byte.h"
#include "../../lib/alloc.h"
#include "../../lib/arena.h"
#include "../../lib/dirlist.h"
#include "../../lib/windoze.h"

#include <sys/stat.h>
#if !WINDOWS_NATIVE
#include <sys/ioctl.h>
#endif

/* reprints "prompt + current cmdline" from scratch (used after the
 * match listing below has scribbled a block of text underneath the
 * in-progress line) and repositions the cursor back where it was --
 * term_left() needs term_pos to already reflect where the cursor
 * visually is, which a raw buffer_put() of the line text does not
 * update itself. */
void
term_complete_redraw(void) {
  const char* prompt;
  size_t plen;
  unsigned long tail;

  if(prompt_number == 1) {
    prompt = prompt_expansion.s;
    plen = prompt_expansion.len;
  } else {
    prompt = var_vdefault(prompt_var, ">", &plen);
  }

  if(prompt)
    buffer_put(term_output, prompt, plen);

  buffer_put(term_output, term_cmdline.s, term_cmdline.len);

  tail = term_cmdline.len - term_pos;
  term_pos = term_cmdline.len;
  buffer_flush(term_output);
  term_left(tail);
}

static int
term_complete_cmp(const void* a, const void* b) {
  return str_diff(*(char* const*)a, *(char* const*)b);
}

extern union node* functions;

/* reserved words that may stand where a command does */
static const char* const term_complete_keywords[] = {
    "case", "do", "done", "elif", "else", "esac", "fi", "for", "function", "if", "then", "until", "while", NULL};

/* words after which another command name follows: "if <cmd>", "{ <cmd>" */
static const char* const term_complete_leaders[] = {
    "{", "!", "if", "then", "elif", "else", "while", "until", "do", NULL};

/* commands whose next word is a command again, and those that take command names */
static const char* const term_complete_runners[] = {"command", "exec", "env", "nohup", "nice", "xargs", NULL};
static const char* const term_complete_lookups[] = {"type", "which", "hash", NULL};

static int
term_complete_is_delim(char c) {
  return c == ' ' || c == '\t' || c == ';' || c == '&' || c == '|' || c == '(' || c == '`' || c == '<' || c == '>';
}

/* is the word starting at 'start' the file of a redirection?  ">f|"  "2>> f|"  ">| f|"  ">& f|" */
static int
term_complete_is_target(unsigned long start) {
  const char* s = term_cmdline.s;

  while(start > 0 && (s[start - 1] == ' ' || s[start - 1] == '\t'))
    start--;

  if(start > 1 && (s[start - 1] == '|' || s[start - 1] == '&') && s[start - 2] == '>')
    return 1;

  return start > 0 && (s[start - 1] == '<' || s[start - 1] == '>');
}

/* is the word starting at 'start' in command position?
 *
 *   "ec|"   "a; ec|"   "x | ec|"   "(ec|"   "if ec|"   "{ ec|"
 * ----------------------------------------------------------------------- */
static int
term_complete_is_command(unsigned long start) {
  const char* s = term_cmdline.s;
  unsigned long e = start, b;
  unsigned int i;

  while(e > 0 && (s[e - 1] == ' ' || s[e - 1] == '\t'))
    e--;

  if(e == 0 || (s[e - 1] != ' ' && term_complete_is_delim(s[e - 1])))
    return 1;

  for(b = e; b > 0 && !term_complete_is_delim(s[b - 1]); b--)
    ;

  for(i = 0; term_complete_leaders[i]; i++)
    if(str_len(term_complete_leaders[i]) == e - b && !str_diffn(term_complete_leaders[i], &s[b], e - b))
      return 1;

  return 0;
}

/* adds 'name' to the candidate list, duplicates included, narrowing the
 * common prefix; a candidate that does not start with 'base' is ignored.
 * The list keeps the pointer: 'name' must stay valid until the list is dropped.
 *
 *   const char*  name    candidate
 *   stralloc*    base    prefix typed so far
 *   stralloc*    common  longest prefix shared by all candidates so far
 *   char***      names   candidate array
 *   unsigned*    nmatch  number of candidates
 *   unsigned*    nalloc  allocated size of *names
 * ----------------------------------------------------------------------- */
static void
term_complete_add(const char* name,
                  const stralloc* base,
                  stralloc* common,
                  char*** names,
                  unsigned int* nmatch,
                  unsigned int* nalloc) {
  unsigned long nlen = str_len(name), j;

  if(nlen < base->len || str_diffn(name, base->s, base->len))
    return;

  /* a newline or another control character cannot be typed into the line safely */
  for(j = 0; j < nlen; j++)
    if((unsigned char)name[j] < ' ' || name[j] == 127)
      return;

  if(++*nmatch == 1) {
    stralloc_copys(common, name);
  } else {
    j = 0;

    while(j < common->len && j < nlen && common->s[j] == name[j])
      j++;

    common->len = j;
  }

  if(*nmatch > *nalloc) {
    *nalloc = *nalloc ? *nalloc * 2 : 16;
    *names = alloc_re(*names, *nalloc * sizeof(char*));
  }

  (*names)[*nmatch - 1] = (char*)name;
}

/* is <name> below <dir> a directory, or a link to one? */
static int
term_complete_isdir(const stralloc* dir, const char* name) {
  struct stat st;
  stralloc path;
  int ret;

  stralloc_init(&path);
  stralloc_copyb(&path, dir->s, str_len(dir->s));
  stralloc_catb(&path, "/", 1);
  stralloc_cats(&path, name);
  stralloc_nul(&path);
  ret = stat(path.s, &st) == 0 && S_ISDIR(st.st_mode);
  stralloc_free(&path);
  return ret;
}

/* sorts the candidates and drops the repeated ones; returns how many are left */
static unsigned int
term_complete_uniq(char** names, unsigned int n) {
  unsigned int i, k = 1;

  if(n < 2)
    return n;

  qsort(names, n, sizeof(char*), term_complete_cmp);

  for(i = 1; i < n; i++)
    if(str_diff(names[i], names[k - 1]))
      names[k++] = names[i];

  return k;
}

/* "Display all N possibilities?" for a long list; one key answers */
static int
term_complete_confirm(unsigned int n) {
  char num[FMT_ULONG], c = 'n';

  if(n <= 100)
    return 1;

  buffer_puts(term_output, "\r\nDisplay all ");
  buffer_put(term_output, num, fmt_ulong(num, n));
  buffer_puts(term_output, " possibilities? (y or n)");
  buffer_flush(term_output);

  if(buffer_getc(&term_input, &c) <= 0)
    return 0;

  return c == 'y' || c == 'Y' || c == ' ';
}

/* prints the list of completion candidates in a multi-column layout,
 * column-major (down each column before moving to the next), same
 * arrangement `ls`/bash use -- then redraws the in-progress line
 * underneath it since the listing has scrolled past it. */
static void
term_complete_list(char** names, unsigned int nmatch, const stralloc* dir) {
  unsigned long maxlen = 0, colwidth, i;
  unsigned int ncols, nrows, row, col;
  int slash;

  if(!term_complete_confirm(nmatch)) {
    buffer_puts(term_output, "\r\n");
    term_complete_redraw();
    return;
  }

  for(i = 0; i < nmatch; i++) {
    unsigned long l = str_len(names[i]);

    if(l > maxlen)
      maxlen = l;
  }

  colwidth = maxlen + 3; /* a "/" and two blanks */
#ifdef HAVE_WINSIZE
  ncols = term_size.ws_col / colwidth;
#else
  ncols = 80 / colwidth; /* no TIOCGWINSZ: assume a stock 80-column terminal */
#endif

  if(ncols < 1)
    ncols = 1;

  nrows = (nmatch + ncols - 1) / ncols;

  buffer_puts(term_output, "\r\n");

  for(row = 0; row < nrows; row++) {
    for(col = 0; col < ncols; col++) {
      unsigned int idx = col * nrows + row;

      if(idx >= nmatch)
        continue;

      buffer_puts(term_output, names[idx]);
      slash = dir && term_complete_isdir(dir, names[idx]);

      if(slash)
        buffer_putc(term_output, '/');

      /* pad out to the column width, but only if this row actually
       * continues into the next column -- no trailing spaces on the
       * last entry of a row */
      if(idx + nrows < nmatch) {
        unsigned long pad = colwidth - str_len(names[idx]) - slash;

        while(pad--)
          buffer_putc(term_output, ' ');
      }
    }

    buffer_puts(term_output, "\r\n");
  }

  buffer_flush(term_output);
  term_complete_redraw();
}

/* finds the start of the word ending at the cursor, honouring quotes and
 * backslashes, and appends the unquoted text to 'cooked'.
 *
 *   "ls my\ fi|"  -> cooked "my fi", *quote 0
 *   "ls \"my fi|" -> cooked "my fi", *quote '"'
 *   unsigned long*  start   index of the word's first character
 *   stralloc*       cooked  word with quotes and escapes removed
 *   char*           quote   open quote at the cursor: 0, '\'' or '"'
 * ----------------------------------------------------------------------- */
static void
term_complete_word(unsigned long* start, stralloc* cooked, char* quote) {
  const char* s = term_cmdline.s;
  unsigned long i;
  char q = 0;

  *start = 0;

  for(i = 0; i < term_pos; i++) {
    char c = s[i];

    if(q == '\'') {
      if(c == '\'')
        q = 0;
      else
        stralloc_catc(cooked, c);
    } else if(c == '\\' && i + 1 < term_pos && (q == 0 || str_chr("\"$\\`", s[i + 1]) < 4)) {
      stralloc_catc(cooked, s[++i]);
    } else if(c == '\'' || c == '"') {
      if(q == 0)
        q = c;
      else if(q == c)
        q = 0;
      else
        stralloc_catc(cooked, c);
    } else if(q == 0 && term_complete_is_delim(c)) {
      *start = i + 1;
      cooked->len = 0;
    } else {
      stralloc_catc(cooked, c);
    }
  }

  *quote = q;
}

/* inserts one completed character, escaped for the quote state at the cursor:
 *
 *   unquoted  my file  ->  my\ file
 *   "..."     a"b      ->  a\"b
 *   '...'     a'b      ->  a'\''b
 * ----------------------------------------------------------------------- */
static void
term_complete_put(char c, char quote) {
  if(quote == '\'') {
    if(c == '\'') {
      term_insertc('\'');
      term_insertc('\\');
      term_insertc('\'');
    }
  } else {
    const char* set = quote ? "\"$\\`" : " \t;&|()<>$`\"'\\*?[]#!{}";

    /* "~" is special only where it starts a word */
    if(set[str_chr(set, c)] ||
       (!quote && c == '~' && (!term_pos || term_complete_is_delim(term_cmdline.s[term_pos - 1]))))
      term_insertc('\\');
  }

  term_insertc(c);
}

/* the command word of the simple command the cursor is in, and how many words follow it before the
 * word being completed: "cd x|" -> "cd", 0; "for v i|" -> "for", 1. Leaders ("if", "{", "!" ...) are
 * skipped. Returns 0 when the word at 'start' is itself the command word.
 *
 *   unsigned long  start  index of the word under the cursor
 *   stralloc*      name   the command word
 *   unsigned*      nargs  words between the command word and 'start'
 * ----------------------------------------------------------------------- */
static int
term_complete_cmdname(unsigned long start, stralloc* name, unsigned int* nargs) {
  const char* s = term_cmdline.s;
  unsigned long i = 0, seg = 0, b, e;
  unsigned int k;
  char q = 0;

  /* the segment after the last ; & | ( or ` outside quotes */
  for(; i < start; i++) {
    if(q) {
      if(s[i] == q)
        q = 0;
    } else if(s[i] == '\'' || s[i] == '"') {
      q = s[i];
    } else if(s[i] == '\\') {
      i++;
    } else if(s[i] == ';' || s[i] == '&' || s[i] == '|' || s[i] == '(' || s[i] == '`') {
      seg = i + 1;
    }
  }

  for(i = seg;;) {
    while(i < start && (s[i] == ' ' || s[i] == '\t'))
      i++;

    if(i >= start)
      return 0;

    for(b = i; i < start && s[i] != ' ' && s[i] != '\t'; i++)
      ;

    e = i;

    for(k = 0; term_complete_leaders[k]; k++)
      if(str_len(term_complete_leaders[k]) == e - b && !str_diffn(term_complete_leaders[k], &s[b], e - b))
        break;

    if(term_complete_leaders[k])
      continue;

    stralloc_copyb(name, &s[b], e - b);
    stralloc_nul(name);
    *nargs = 0;

    for(;;) {
      while(i < start && (s[i] == ' ' || s[i] == '\t'))
        i++;

      if(i >= start)
        return 1;

      (*nargs)++;

      while(i < start && s[i] != ' ' && s[i] != '\t')
        i++;
    }
  }
}

/* adds the names of all shell variables */
static void
term_complete_vars(arena* a, const stralloc* base, stralloc* common, char*** names, unsigned int* nmatch, unsigned int* nalloc) {
  struct var* v;

  for(v = var_list; v; v = v->gnext) {
    char* n;

    if(v->len < base->len || str_diffn(v->s, base->s, base->len))
      continue;

    n = arena_alloc(a, v->len + 1, 1);
    byte_copy(n, v->len, v->s);
    n[v->len] = '\0';
    term_complete_add(n, base, common, names, nmatch, nalloc);
  }
}

/* adds the entries of the $PATH directories */
static void
term_complete_path(arena* a, const stralloc* base, stralloc* common, char*** names, unsigned int* nmatch, unsigned int* nalloc) {
  const char* p = var_value("PATH", NULL);
  struct dirlist dl;
  const char* rec;
  char dir[1024];

  while(p && *p) {
    size_t n = str_chr(p, ':');

    if(n && n < sizeof(dir)) {
      byte_copy(dir, n, p);
      dir[n] = '\0';
      dl = dirlist_read(a, dir, DIRLIST_NOHIDDEN);

      if(dl.s)
        dirlist_foreach(rec, dl)
          term_complete_add(dirlist_name(rec), base, common, names, nmatch, nalloc);
    }

    p += n;

    if(*p)
      p++;
  }
}

/* adds the signal names (HUP, INT ...), each with 'pre' in front ("-" for "kill -HU") */
static void
term_complete_sigs(arena* a, const char* pre, const stralloc* base, stralloc* common, char*** names, unsigned int* nmatch, unsigned int* nalloc) {
  int i;
  size_t pl = str_len(pre);

  for(i = 1; i < 32; i++) {
    const char* n = sig_name(i);
    char* d;
    size_t nl;

    if(!n)
      continue;

    nl = str_len(n);
    d = arena_alloc(a, pl + nl + 1, 1);
    byte_copy(d, pl, pre);
    byte_copy(d + pl, nl + 1, n);
    term_complete_add(d, base, common, names, nmatch, nalloc);
  }
}

/* adds the alias names, for "unalias" and "alias" */
static void
term_complete_aliases(arena* a, const stralloc* base, stralloc* common, char*** names, unsigned int* nmatch, unsigned int* nalloc) {
  struct alias* al;

  for(al = alias_scan.list; al; al = al->next) {
    char* n = arena_alloc(a, al->namelen + 1, 1);

    byte_copy(n, al->namelen, al->def);
    n[al->namelen] = '\0';
    term_complete_add(n, base, common, names, nmatch, nalloc);
  }
}

/* is <name> one of the NUL-terminated strings in <list>? */
static int
term_complete_oneof(const char* name, const char* const* list) {
  while(*list)
    if(!str_diff(name, *list++))
      return 1;

  return 0;
}

/* adds "%1", "%2" ... for the jobs of the current shell */
static void
term_complete_jobs(arena* a, const stralloc* base, stralloc* common, char*** names, unsigned int* nmatch, unsigned int* nalloc) {
  struct job* j;

  for(j = job_first(); j; j = j->next) {
    char* d = arena_alloc(a, FMT_ULONG + 1, 1);

    d[0] = '%';
    d[1 + fmt_ulong(d + 1, (unsigned long)j->id)] = '\0';
    term_complete_add(d, base, common, names, nmatch, nalloc);
  }
}

/* replaces $NAME and ${NAME} in a directory part, for looking it up only; 0 if one is unset
 * or is anything longer ("${x:-y}"), so that nothing is offered. Nothing is ever run.
 * ----------------------------------------------------------------------- */
static int
term_complete_vardir(stralloc* out, const stralloc* dir) {
  const char* s = dir->s;
  size_t i, n;
  stralloc name;
  int ret = 1;

  stralloc_init(&name);

  for(i = 0; ret && i < dir->len; i++) {
    int braced = s[i] == '$' && i + 1 < dir->len && s[i + 1] == '{';
    size_t b = i + 1 + braced;

    for(n = 0; s[i] == '$' && b + n < dir->len && parse_isname(s[b + n], n); n++)
      ;

    if(braced && (!n || b + n >= dir->len || s[b + n] != '}')) {
      ret = 0;
    } else if(n) {
      const char* v;
      size_t vlen;

      stralloc_copyb(&name, &s[b], n);
      stralloc_nul(&name);

      if((v = var_value(name.s, &vlen)))
        stralloc_catb(out, v, vlen);
      else
        ret = 0;

      i = b + n - 1 + braced;
    } else {
      stralloc_catc(out, s[i]);
    }
  }

  stralloc_free(&name);
  return ret;
}

/* "\$" or a single quote before the cursor: a "$" in the word may be a literal one */
static int
term_complete_literal_dollar(unsigned long start) {
  unsigned long i;

  for(i = start; i < term_pos; i++)
    if(term_cmdline.s[i] == '\'' || (term_cmdline.s[i] == '\\' && i + 1 < term_pos && term_cmdline.s[i + 1] == '$'))
      return 1;

  return 0;
}

/* minimal filename tab-completion; in command position (first word of a
 * simple command) also completes reserved words, builtins and functions.
 *
 * Finds the start of the word under the cursor (back to the previous
 * space/tab or the start of the line -- no quote/escape awareness,
 * this is deliberately simple), splits it into a directory part (the
 * text up to and including the last '/', or "." if there is none) and
 * a filename prefix, then lists that directory looking for entries
 * starting with the prefix. Any characters common to every match
 * beyond the prefix already typed are inserted via term_insertc() (so
 * the normal terminal redraw logic doesn't need duplicating here); if
 * that leaves exactly one candidate, a trailing '/' (directory) or
 * space (plain file) is appended too, same as bash/readline's minimal
 * behavior. If there is more than one candidate, every match is also
 * printed in a column view below the line, again like bash.
 * ----------------------------------------------------------------------- */
void
term_complete(void) {
  unsigned long start, wlen, dlen, blen, i;
  const char *word, *slash, *bstart;
  char quote;
  stralloc cooked, dir, base, common, realdir;
  arena names_a;
  struct dirlist dl;
  const char* rec;
  unsigned int nmatch = 0;
  char** names = NULL;
  unsigned int nalloc = 0;
  unsigned int nfile, nargs = 0;
  int hascmd, varmode = 0, dirsonly = 0, nofiles = 0, braced = 0, sigmode = 0, jobmode = 0, aliasmode = 0;
  stralloc cmd;
  int baddir = 0, target, assign = 0, command;

  stralloc_init(&cooked);
  term_complete_word(&start, &cooked, &quote);
  stralloc_nul(&cooked);
  stralloc_init(&cmd);
  /* a redirection takes a file, whatever the command is */
  target = term_complete_is_target(start);
  hascmd = !target && term_complete_cmdname(start, &cmd, &nargs);

  word = cooked.s;
  wlen = cooked.len;

  /* "NAME=value": the value alone is completed */
  for(i = 0; i < wlen && parse_isname(word[i], i); i++)
    ;

  if(i && i < wlen && word[i] == '=') {
    assign = 1;
    word += i + 1;
    wlen -= i + 1;
  }

  slash = NULL;

  for(i = 0; i < wlen; i++)
    if(word[i] == '/')
      slash = &word[i];

  dlen = slash ? (unsigned long)(slash - word) + 1 : 0;
  bstart = slash ? slash + 1 : word;
  blen = wlen - dlen;

  /* what the word is for: a variable ("$HO", "${HO", "unset HO"), a directory ("cd d"), the "in" of a for or case */
  if(!slash && quote != '\'' && wlen && word[0] == '$') {
    varmode = 1;
    braced = wlen > 1 && word[1] == '{';
    bstart = word + 1 + braced;
    blen = wlen - 1 - braced;
  } else if(!slash && wlen && word[0] == '%' && hascmd &&
            (!str_diff(cmd.s, "fg") || !str_diff(cmd.s, "bg") || !str_diff(cmd.s, "wait") || !str_diff(cmd.s, "kill") ||
             !str_diff(cmd.s, "jobs"))) {
    jobmode = 1;
  } else if(!slash && wlen && word[0] == '-' && hascmd && !str_diff(cmd.s, "kill")) {
    sigmode = 1;
  } else if(!slash && hascmd && !str_diff(cmd.s, "trap") && nargs >= 1) {
    sigmode = 2;
  } else if(!slash && !assign && hascmd && (!str_diff(cmd.s, "unalias") || !str_diff(cmd.s, "alias"))) {
    aliasmode = 1;
  } else if(!slash && !assign && hascmd && (!str_diff(cmd.s, "unset") || !str_diff(cmd.s, "export") || !str_diff(cmd.s, "readonly"))) {
    varmode = 1;
  } else if(hascmd && (!str_diff(cmd.s, "cd") || !str_diff(cmd.s, "pushd"))) {
    dirsonly = 1;
  } else if(hascmd && nargs == 1 && (!str_diff(cmd.s, "for") || !str_diff(cmd.s, "case"))) {
    nofiles = 1;
  }

  stralloc_init(&dir);
  stralloc_init(&base);
  stralloc_init(&common);
  stralloc_init(&realdir);

  if(dlen)
    stralloc_catb(&dir, word, dlen);
  else
    stralloc_cats(&dir, ".");

  stralloc_nul(&dir);
  stralloc_catb(&base, bstart, blen);
  stralloc_nul(&base);

  /* resolve a leading tilde-prefix in the typed directory part against
     the real filesystem for opendir()/stat() purposes only -- what's
     actually shown/inserted on the command line (word/term_cmdline)
     never gets touched, so "~/doc<TAB>" completes against $HOME/doc*
     on disk but the line still reads "~/documents/" afterward,
     matching bash/readline. */
  {
    stralloc home;
    size_t prefixlen;

    stralloc_init(&home);

    if(expand_tilde_lookup(dir.s, dir.len, 0, &home, &prefixlen)) {
      stralloc_cat(&realdir, &home);
      stralloc_catb(&realdir, dir.s + prefixlen, dir.len - prefixlen);
    } else {
      stralloc_cat(&realdir, &dir);
    }

    stralloc_free(&home);
  }

  if(!term_complete_literal_dollar(start) && byte_chr(realdir.s, realdir.len, '$') < realdir.len) {
    stralloc typed = realdir;

    stralloc_init(&realdir);
    baddir = !term_complete_vardir(&realdir, &typed);
    stralloc_free(&typed);
  }

  stralloc_nul(&realdir);

  /* the names stay in this arena until the end, the candidate list points into it */
  arena_init(&names_a, &arena_heap, 0);

  /* only offer dotfiles once the user has actually typed a leading
     "." -- same convention every other shell's completion uses */
  if(sigmode) {
    term_complete_sigs(&names_a, sigmode == 1 ? "-" : "", &base, &common, &names, &nmatch, &nalloc);
    dl.s = NULL;
  } else if(jobmode) {
    term_complete_jobs(&names_a, &base, &common, &names, &nmatch, &nalloc);
    dl.s = NULL;
  } else if(aliasmode) {
    term_complete_aliases(&names_a, &base, &common, &names, &nmatch, &nalloc);
    dl.s = NULL;
  } else if(varmode) {
    term_complete_vars(&names_a, &base, &common, &names, &nmatch, &nalloc);
    dl.s = NULL;
  } else if(nofiles) {
    term_complete_add("in", &base, &common, &names, &nmatch, &nalloc);
    dl.s = NULL;
  } else if(baddir) {
    dl.s = NULL;
  } else {
    dl = dirlist_read(&names_a, realdir.s, base.len ? DIRLIST_DOTS : DIRLIST_NOHIDDEN);
  }

  if(dl.s)
    dirlist_foreach(rec, dl) {
      /* "cd": directories only (a link or an unknown type is looked at) */
      if(dirsonly && dirlist_type(rec) != DL_DIR &&
         !((dirlist_type(rec) == DL_LNK || dirlist_type(rec) == DL_UNKNOWN) &&
           term_complete_isdir(&realdir, dirlist_name(rec))))
        continue;

      term_complete_add(dirlist_name(rec), &base, &common, &names, &nmatch, &nalloc);
    }

  nfile = varmode || sigmode || jobmode || aliasmode || nofiles ? 0 : nmatch; /* how many are file names */

  /* first word of a command, and something typed: also offer the
     reserved words, builtins and functions (not for a bare TAB, which
     would list every one of them) */
  command = !assign && !target &&
            (term_complete_is_command(start) || (hascmd && nargs == 0 && term_complete_oneof(cmd.s, term_complete_runners)) ||
             (hascmd && term_complete_oneof(cmd.s, term_complete_lookups)));

  if(!dlen && !varmode && base.len && command) {
    union node* f;
    struct builtin_cmd* b;

    for(i = 0; term_complete_keywords[i]; i++)
      term_complete_add(term_complete_keywords[i], &base, &common, &names, &nmatch, &nalloc);

    for(b = builtin_table; b->name; b++)
      term_complete_add(b->name, &base, &common, &names, &nmatch, &nalloc);

    for(f = functions; f; f = f->next)
      term_complete_add(f->nfunc.name, &base, &common, &names, &nmatch, &nalloc);

    term_complete_path(&names_a, &base, &common, &names, &nmatch, &nalloc);
  }

  nmatch = term_complete_uniq(names, nmatch);

  if(nmatch && common.len > base.len)
    for(i = base.len; i < common.len; i++)
      term_complete_put(common.s[i], quote);

  if(nmatch == 1 && !nfile) {
    if(varmode && braced)
      term_insertc('}');

    if(quote)
      term_insertc(quote);

    term_insertc(' ');
  } else if(nmatch == 1) {
    struct stat st;
    stralloc full;

    /* "dir"/"realdir" is "." when the word had no '/' of its own --
       that's only meaningful to opendir(), not as a path prefix
       (there's no separator to join it to "common" with), so build
       the stat() target from the directory part actually typed (if
       any) instead of always going through "realdir". Using
       "realdir" rather than the raw "word" here (unlike the comment
       below used to say) is what makes a tilde-prefixed directory
       part stat()-able at all. */
    stralloc_init(&full);

    if(dlen)
      stralloc_cat(&full, &realdir);

    stralloc_cat(&full, &common);
    stralloc_nul(&full);

    if(stat(full.s, &st) == 0 && S_ISDIR(st.st_mode))
      term_insertc('/');
    else {
      if(quote)
        term_insertc(quote);

      term_insertc(' ');
    }

    stralloc_free(&full);
  } else if(nmatch > 1 && common.len <= base.len) {
    term_complete_list(names, nmatch, nfile ? &realdir : NULL);
  }

  alloc_free(names);
  arena_free(&names_a);

  stralloc_free(&cooked);
  stralloc_free(&cmd);
  stralloc_free(&dir);
  stralloc_free(&base);
  stralloc_free(&common);
  stralloc_free(&realdir);
}
