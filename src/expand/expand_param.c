#include "../features.h"
#include "../eval.h"
#include "../expand.h"
#include "../job.h"
#include "../sh.h"
#include "../source.h"
#include "../tree.h"
#include "../fdtable.h"
#include "../var.h"
#include "../term.h"

#include "../../lib/uint16.h"
#include "../../lib/uint32.h"
#include "../../lib/fmt.h"
#include "../../lib/path.h"
#include "../../lib/str.h"
#include "../../lib/scan.h"
#include "../../lib/utf8.h"

#include <stdlib.h>
#include <stdint.h>

struct range {
  int32_t offset;
  int32_t length;
};

/* return 1 if the current locale is UTF-8 (LC_ALL, LC_CTYPE, or LANG ends
 * with "UTF-8" or "utf8", case-insensitive), 0 otherwise */
int
locale_is_utf8(void) {
  const char* lc_all = var_value("LC_ALL", NULL);
  const char* lc_ctype = var_value("LC_CTYPE", NULL);
  const char* lang = var_value("LANG", NULL);
  return u8locale(lc_all, lc_ctype, lang);
}

/* bytes of the character that ends at v[i] (i > 0): 1 plus its
 * continuation bytes (0x80-0xBF), at most 4 in total */
static size_t
u8charlen_back(const char* v, size_t i) {
  size_t k = 0;

  while(k < 3 && (unsigned char)v[i - 1 - k] >= 0x80 && (unsigned char)v[i - 1 - k] <= 0xBF)
    k++;

  return k + 1;
}

/* one step of the #/% trimming loops: a byte, or in a UTF-8 locale the
 * next (fwd) / previous (i - L) whole character; a sentinel ends the
 * loop ((vlen + 1) forward, -1 backward) */
static int
trim_step(const char* v, size_t vlen, size_t i, int fwd, int utf8) {
  if(!utf8)
    return fwd ? (int)i + 1 : (int)i - 1;

  if(fwd)
    return i >= vlen ? (int)vlen + 1 : (int)i + u8charlen(v + i, vlen - i);

  return i == 0 ? -1 : (int)i - u8charlen_back(v, i);
}

/* ${v:offset:length} clipped to [from, to]: a negative offset counts from
 * the end, a negative length stops that far before the end, INT32_MAX
 * (no length given) runs to the end
 * ----------------------------------------------------------------------- */
static inline struct range
limit(const struct range* in, int from, int to) {
  struct range out;
  long long off = in->offset, end;

  if(off < 0)
    off += to;

  off = off < from ? from : off > to ? to : off;
  end = in->length < 0 ? (long long)to + in->length : off + in->length;
  end = end < off ? off : end > to ? to : end;
  out.offset = (int32_t)off;
  out.length = (int32_t)(end - off);
  return out;
}

/* param->word may start with a "~"/"~name" that has to resolve against
 * the live $HOME/passwd db (POSIX 2.6.1) -- but it's part of the
 * permanent, reused parse tree, so expand_tilde_word()'s in-place splice
 * must only ever run on a private copy, same as expand_args.c already
 * does for top-level command arguments. Returns `word` itself when no
 * copy was needed; pair with expand_param_tilde_free().
 * ----------------------------------------------------------------------- */
static union node*
expand_param_tilde(union node* word) {
  if(!expand_tilde_needed(word))
    return word;

  word = tree_copy(word);
  expand_tilde_word(word);
  return word;
}

static void
expand_param_tilde_free(union node* word, union node* orig) {
  if(word != orig)
    tree_free(word);
}

#if WITH_PARAM_RANGE
/* "offset" or "offset:length", blanks and parentheses around a number allowed: " -2", "(-3):2" */
static int
expand_range(union node* word, struct range* r) {
  stralloc sa;
  const char* t;
  size_t p, q;
  int ok = 0;

  expand_copysa(word, &sa, 0);
  stralloc_nul(&sa);
  t = sa.s;

  while(*t == ' ' || *t == '\t' || *t == '(')
    t++;

  if((p = scan_int(t, &r->offset)) > 0) {
    t += p;

    while(*t == ')' || *t == ' ' || *t == '\t')
      t++;

    r->length = INT32_MAX;

    if(!*t) {
      ok = 1;
    } else if(*t == ':') {
      t++;

      while(*t == ' ' || *t == '\t' || *t == '(')
        t++;

      ok = (q = scan_int(t, &r->length)) > 0 || !*t;

      if(!ok)
        r->length = INT32_MAX;
    }
  }

  if(!ok)
    r->offset = INT32_MIN;

  stralloc_free(&sa);
  return ok;
}

#endif

void
expand_param(struct nargparam* param, wordlist* wl, int flags) {
  stralloc value;
  const char* v = NULL;
  char tmpbuf[FMT_ULONG]; /* v may point here after the block that fills it */
  size_t vlen = 0;
  bool is_set = true;
#if WITH_PARAM_RANGE
  bool range_done = false; /* ${*:o:l} already picked its parameters */
#endif

  stralloc_init(&value);

  /* treat special arguments */
  if(param->flag & S_SPECIAL) {
    int special = param->flag & S_SPECIAL;

    /* unquoted $* with IFS="" cannot be split afterwards: one field per
       parameter, like $@ */
    if(special == S_ARGV && (param->flag & S_TABLE) == S_UNQUOTED && !(flags & X_NOSPLIT) &&
       !var_vdefault("IFS", IFS_DEFAULT, NULL)[0])
      special = S_ARGVS;

    /* ${#@} and ${#*}: how many parameters there are */
    if((special == S_ARGV || special == S_ARGVS) && (param->flag & S_STRLEN)) {
      char lstr[FMT_ULONG];

      wordlist_cat(wl, lstr, fmt_ulong(lstr, sh->arg.c), flags);
      stralloc_free(&value);
      return;
    }

    /* ${@:-w} with no parameters is "unset": the operator applies */
    if((special == S_ARGVS || special == S_ARGV) && !sh->arg.c &&
       (param->word || (param->flag & S_VAR) != S_DEFAULT)) {
      special = 0; /* no case below applies: v stays NULL */
      is_set = false;
    }

    switch(special) {
      /* $# substitution */
      case S_ARGC: {
        stralloc_catulong0(&value, sh->arg.c, 0);
        break;
      }

      /* $* substitution */
      case S_ARGV: {
        size_t i;
        const char* ifs = var_vdefault("IFS", IFS_DEFAULT, NULL);
        struct range r = {0, sh->arg.c};

#if WITH_PARAM_RANGE
        if((param->flag & S_VAR) == S_RANGE && expand_range(param->word, &r)) {
          if(r.offset > 0)
            r.offset--; /* ${*:2} starts at $2 */

          r = limit(&r, 0, sh->arg.c);
          range_done = true;
        } else
#endif
          r.length = sh->arg.c;

        for(i = r.offset; i < (size_t)r.offset + r.length; i++) {
          if(i > (size_t)r.offset && ifs[0])
            stralloc_catc(&value, ifs[0]);

          stralloc_cats(&value, sh->arg.v[i]);
        }

        break;
      }

      /* $@ substitution */
      case S_ARGVS: {
        unsigned int i, e;
        struct range r = {0, sh->arg.c};

#if WITH_PARAM_RANGE
        if((param->flag & S_VAR) == S_RANGE) {

          if(expand_range(param->word, &r)) {
            if(r.offset > 0)
              r.offset--; /* ${@:2} starts at $2 */

            r = limit(&r, 0, sh->arg.c);
          } else {

            if(r.offset == INT32_MIN)
              sh_msg("expecting offset\n");
            else if(r.length == INT32_MAX)
              sh_msg("expecting length\n");

            return;
          }
        }
#endif
        int op = param->flag & S_VAR; /* what each parameter still gets */

#if WITH_PARAM_RANGE
        if(op == S_RANGE)
          op = 0;
#endif
        struct nargparam arg = {N_ARGPARAM, S_ARG | op, NULL, NULL, param->word, 0};

        for(i = r.offset, e = r.offset + r.length; i < e;) {
          arg.numb = 1 + i;

          expand_param(&arg, wl, flags);
          i++;

          /* the next parameter starts a field of its own */
          if(i < sh->arg.c)
            wordlist_break(wl);
        }

        return;
      }

      /* $? substitution */
      case S_EXITCODE: {
        stralloc_catulong0(&value, sh->exitcode, 0);
        break;
      }

      /* $- substitution */
      case S_FLAGS:
        stralloc_ready(&value, 16);
        value.len = sh_fmtflags(value.s, &sh->opts);
        break;

      /* $! substitution: pid of the most recently backgrounded
         command, or empty if nothing has been backgrounded yet */
      case S_BGEXCODE:
        if(job_bgpid)
          stralloc_catulong0(&value, job_bgpid, 0);
        else
          is_set = false;
        break;

        /* $[0-9] arg subst */
      case S_ARG: {
        if(param->numb == 0)
          stralloc_cats(&value, sh_argv0);
        else if((unsigned)(param->numb - 1) < sh->arg.c)
          stralloc_cats(&value, (sh->arg.v /* + sh->arg.s*/)[param->numb - 1]);
        else
          is_set = false;

        break;
      }

        /* $$ arg subst */
      case S_PID: {
        stralloc_catulong0(&value, sh_shpid, 0);
        break;
      }
    }

    /* special parameters are always set, even when their value is the
       empty string -- e.g. an empty positional parameter inside "$@"
       must still produce an (empty) word, not be treated as unset and
       dropped entirely by the S_DEFAULT case below */
    stralloc_nul(&value);

    /* nounset for a bare special parameter, e.g. $! with no background job */
    if(sh->opts.unset && !is_set && (param->flag & (S_VAR | S_DASH | S_NULL | S_STRLEN)) == S_DEFAULT &&
       !param->word) {
      sh_msg(param->name);
      buffer_putsflush(fd_err->w, ": unbound variable\n");
      if(!sh_interactive)
        sh_raise_exit(1);
      expand_error = 1;
      goto fail;
    }
    /* ${*:-w}, ${#:=w}: ':' also treats an empty value as unset */
    if(is_set && !(value.len == 0 && (param->flag & S_NULL))) {
      v = value.s;
      vlen = value.len;
    }
  }

  /* ..and variable substitutions */
  else {
    size_t offset;

    if(var_random_active && str_equal(param->name, "RANDOM")) {
      uint16 random = var_random_next();

      v = tmpbuf;
      vlen = fmt_ulong(tmpbuf, random);

      /* $LINENO:  source line of the reference, captured at parse time.
         $LINES:   terminal rows
         $COLUMNS: terminal columns

         Static buffer is safe since v is consumed by the immediately-
         following wordlist_cat below. */
    } else if(str_equal(param->name, "LINENO")
#ifdef HAVE_WINSIZE
              || (str_equal(param->name, "LINES") && term_size.ws_row) ||
              (str_equal(param->name, "COLUMNS") && term_size.ws_col)
#endif
    ) {
      unsigned long n;

      switch(param->name[4]) {
#ifdef HAVE_WINSIZE
        case 'S': n = term_size.ws_row; break;
        case 'M': n = term_size.ws_col; break;
#endif
        default: n = param->loc.line; break;
      }

      vlen = fmt_ulong(tmpbuf, n);
      tmpbuf[vlen] = '\0';
      v = tmpbuf;

      /* look for the variable.
         if the S_NULL flag is set and we have a var which is null
         set v to NULL */
    } else if((v = var_get(param->name, &offset))) {
      if(v[offset] == '\0' && (param->flag & S_NULL)) {
        v = NULL;
        vlen = 0;
      } else {
        v = &v[offset];
        vlen = str_len(v);
      }
      /* POSIX exempts "${parameter:-word}" and friends ("=", "?", "+")
         from nounset -- each has its own defined behavior for unset,
         handled below once v is left NULL here. Only a bare
         ${parameter}/$parameter and the trimming forms ${x#w} ${x%w}
         are what nounset actually guards. */
    } else if(sh->opts.unset && (((param->flag & (S_VAR | S_DASH | S_NULL)) == S_DEFAULT && !param->word) ||
                                 (param->flag & S_VAR) == S_RSSFX || (param->flag & S_VAR) == S_RLSFX ||
                                 (param->flag & S_VAR) == S_RSPFX || (param->flag & S_VAR) == S_RLPFX
#if WITH_PARAM_REPLACE
                                 || (param->flag & S_VAR) >= S_REPLACE
#endif
                                 )) {
      sh_msg(param->name);
      buffer_putsflush(fd_err->w, ": unbound variable\n");

      /* POSIX: a non-interactive shell must exit outright here, not
         just fail this one word. Avoids having to free/unlink `n`,
         which is a placeholder already linked into the caller's
         argument list. Checks sh_interactive (sh.h), the whole
         session's own interactive-ness -- not source->mode's
         per-buffer SOURCE_IACTIVE, which would wrongly fire inside
         any `.`-sourced file even in an interactive session. */
      if(!sh_interactive)
        sh_raise_exit(1);

      expand_error = 1;
      goto fail;
    }
  }

  /* check for S_STRLEN substitution */
  if(param->flag & S_STRLEN) {
    char lstr[FMT_ULONG];
    size_t count = locale_is_utf8() ? u8count(v, vlen) : vlen;

    wordlist_cat(wl, lstr, fmt_ulong(lstr, count), flags);
    stralloc_free(&value);
    return;
  }

  /* otherwise expand the apropriate variable/word subst */
  switch(param->flag & S_VAR) {
    /* return word if parameter unset (or null) */
    case S_DEFAULT: {
      if(v)
        wordlist_cat(wl, v, vlen, flags);
      /* unset, substitute */
      else if(param->word) {
        union node* word = expand_param_tilde(param->word);

        expand_arg(word, wl, flags | X_SUBWORD);
        expand_param_tilde_free(word, param->word);
      }

      break;
    }
    /* if parameter unset (or null) then expand word to it and substitute paramter */
    case S_ASGNDEF: {
      if(v)
        wordlist_cat(wl, v, vlen, flags);
      else {
        /* the open field may already hold text from earlier pieces of
           the surrounding word; expand_arg() below appends onto it,
           so only the bytes after this snapshot are the value to assign. */
        size_t before = wl->has && !wl->closed ? wl->cur->len : 0;
        unsigned had = wl->has, closed = wl->closed, pend = wl->pend;
        unsigned state = wl->state;
        union node* word = expand_param_tilde(param->word);

        expand_arg(word, wl, flags | X_NOSPLIT);
        expand_param_tilde_free(word, param->word);
        /* ${1:=x}, ${*:=x}: only a NAME can be assigned */
        char c = param->name[0];
        int isname = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';

        if(!isname) {
          sh_msg(param->name);
          buffer_putsflush(fd_err->w, ": cannot assign in this way\n");
        }
        if(EVAL_UNWINDING())
          goto fail;

        if(!isname || !var_setv(param->name, wl->cur->s + before, wl->cur->len - before, V_DEFAULT)) {
          if(!sh_interactive)
            sh_raise_exit(1);

          expand_error = 1;
          goto fail;
        }

        /* "${IFS=X}" changes how the rest of the command splits */
        if(wl->ar)
          wl->ifs = var_vdefault("IFS", IFS_DEFAULT, NULL);

        /* unquoted, the assigned value splits like ${x:-word}: take it
           back out of the open field and add it again through wordlist_cat() */
        if(!(flags & (X_NOSPLIT | X_QUOTED))) {
          size_t off;
          const char* a = var_get(param->name, &off);

          if(a && a[off]) {
            wl->has = had, wl->closed = closed, wl->pend = pend, wl->state = state;
            wl->cur->len = before;
            wordlist_cat(wl, &a[off], str_len(&a[off]), flags);
          }
        }
      }

      break;
    }

    /* indicate error if null or unset */
    case S_ERRNULL: {
      if(v)
        wordlist_cat(wl, v, vlen, flags);
      else {
        stralloc msg = {0, 0, 0};

        if(param->word) {
          union node* word = expand_param_tilde(param->word);

          expand_copysa(word, &msg, flags);
          expand_param_tilde_free(word, param->word);
        }
        if(!param->word)
          stralloc_cats(&msg, "parameter null or not set");

        if(param->name && param->name[0]) {
          stralloc named = {0, 0, 0};

          stralloc_cats(&named, param->name);
          stralloc_cats(&named, ": ");
          stralloc_catb(&named, msg.s, msg.len);
          stralloc_nul(&named);
          sh_error(named.s);
          stralloc_free(&named);
        } else {
          stralloc_nul(&msg);
          sh_error(msg.s);
        }

        stralloc_free(&msg);

        /* POSIX 2.8.1: an expansion error ends a non-interactive
           shell; an interactive one just fails this command.
           sh_interactive (sh.h) is the whole session's own
           interactive-ness -- see the matching check above for why
           source->mode's SOURCE_IACTIVE bit is the wrong thing to
           check here. */
        if(!sh_interactive)
          sh_raise_exit(1);

        expand_error = 1;
        goto fail;
      }

      break;
    }

    /* if parameter unset (or null) then substitute null, otherwise substitute word */
    case S_ALTERNAT: {
      if(v) {
        union node* word = expand_param_tilde(param->word);

        expand_arg(word, wl, flags | X_SUBWORD);
        expand_param_tilde_free(word, param->word);
      }
      break;
    }

    /* remove smallest matching suffix */
    case S_RSSFX: {
      int i;
      int utf8;
      stralloc sa;

      /* ${var#pattern}/${var%pattern} and friends aren't pathname
         expansion (POSIX 2.6.2 has no "leading dot must be matched
         explicitly" rule for this notation), so SH_FNM_PERIOD must
         not be passed here. */
      utf8 = locale_is_utf8();
      if(v && vlen) {
        union node* word = expand_param_tilde(param->word);

        expand_copysa(word, &sa, X_PATTERN);
        expand_param_tilde_free(word, param->word);

        for(i = vlen; i >= 0; i = trim_step(v, vlen, (size_t)i, 0, utf8))
          if(path_fnmatch(sa.s, sa.len, v + i, vlen - i, utf8 ? PATH_FNM_UTF8 : 0) == 0)
            break;

        stralloc_free(&sa);

        wordlist_cat(wl, v, (i < 0 ? vlen : (size_t)i), flags);
      }

      break;
    }

    /* remove largest matching suffix */
    case S_RLSFX: {
      unsigned int i;
      int utf8;
      stralloc sa;

      utf8 = locale_is_utf8();
      if(v && vlen) {
        union node* word = expand_param_tilde(param->word);

        expand_copysa(word, &sa, X_PATTERN);
        expand_param_tilde_free(word, param->word);

        for(i = 0; i <= vlen; i = (unsigned)trim_step(v, vlen, i, 1, utf8))
          if(path_fnmatch(sa.s, sa.len, v + i, vlen - i, utf8 ? PATH_FNM_UTF8 : 0) == 0)
            break;

        stralloc_free(&sa);

        wordlist_cat(wl, v, (i > vlen ? vlen : i), flags);
      }

      break;
    }

    /* remove smallest matching prefix */
    case S_RSPFX: {
      unsigned int i;
      int utf8;
      stralloc sa;

      utf8 = locale_is_utf8();
      if(v && vlen) {
        union node* word = expand_param_tilde(param->word);

        expand_copysa(word, &sa, X_PATTERN);
        expand_param_tilde_free(word, param->word);

        for(i = 0; i <= vlen; i = (unsigned)trim_step(v, vlen, i, 1, utf8))
          if(path_fnmatch(sa.s, sa.len, v, i, utf8 ? PATH_FNM_UTF8 : 0) == 0)
            break;

        if(i > vlen)
          i = 0;

        stralloc_free(&sa);

        wordlist_cat(wl, v + i, vlen - i, flags);
      }

      break;
    }

    /* remove largest matching prefix */
    case S_RLPFX: {
      int i;
      int utf8;
      stralloc sa;

      utf8 = locale_is_utf8();
      if(v && vlen) {
        union node* word = expand_param_tilde(param->word);

        expand_copysa(word, &sa, X_PATTERN);
        expand_param_tilde_free(word, param->word);

        for(i = vlen; i > 0; i = trim_step(v, vlen, (size_t)i, 0, utf8))
          if(path_fnmatch(sa.s, sa.len, v, i, utf8 ? PATH_FNM_UTF8 : 0) == 0)
            break;

        stralloc_free(&sa);

        wordlist_cat(wl, v + i, vlen - i, flags);
      }

      break;
    }

#if WITH_PARAM_REPLACE
    case S_REPLACE:
    case S_REPLACEALL:
    case S_REPLPFX:
    case S_REPLSFX: {
      stralloc pat, rep, out;

      if(v) {
        union node* word = expand_param_tilde(param->word);

        expand_copysa(word, &pat, X_PATTERN);
        expand_param_tilde_free(word, param->word);
        stralloc_init(&rep);
        stralloc_init(&out);

        if(param->word->next) {
          word = expand_param_tilde(param->word->next);
          expand_copysa(word, &rep, 0);
          expand_param_tilde_free(word, param->word->next);
        }

        expand_param_replace(&out, v, vlen, &pat, &rep, param->flag & S_VAR);
        stralloc_nul(&out);
        wordlist_cat(wl, out.s, out.len, flags);

        stralloc_free(&pat);
        stralloc_free(&rep);
        stralloc_free(&out);
      }

      break;
    }
#endif

#if WITH_PARAM_RANGE
    /* character or field range */
    case S_RANGE: {
      if(v && range_done) {
        wordlist_cat(wl, v, vlen, flags);
      } else if(v && vlen) {
        struct range r = {0, vlen};

        if(expand_range(param->word, &r)) {
          r = limit(&r, 0, vlen);

          wordlist_cat(wl, v + r.offset, r.length, flags);
        } else {

          if(r.offset == INT32_MIN)
            sh_msg("expecting offset\n");
          else if(r.length == INT32_MAX)
            sh_msg("expecting length\n");
        }
      }
      break;
    }
#endif
  }

fail:
  stralloc_free(&value);
}
