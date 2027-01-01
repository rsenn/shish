#include "../eval.h"
#include "../trace.h"
#include "../expand.h"
#include "../../lib/path.h"
#include "../../lib/stralloc.h"
#include "../tree.h"
#include "../fdtable.h"
#include "../features.h"
#include "../sh.h"

/* runs the matched clause's list, and those it falls through to */
static int
eval_case_body(struct eval* e, union node* node) {
#if WITH_POSIX_2024
  /* only the last list may be a tail command */
  int ex = e->flags & E_EXIT;

  e->flags &= ~E_EXIT;

  for(; node->ncasenode.fallthru && node->next; node = node->next) {
    sh->exitcode = eval_tree(e, node->ncasenode.cmds, E_LIST);

    if(EVAL_UNWINDING())
      return sh->exitcode;

    TRACE(TRACE_EVAL, "case.fallthru", trace_int("status", sh->exitcode));
  }

  e->flags |= ex;
#endif

  return eval_tree(e, node->ncasenode.cmds, E_LIST);
}

/* evaluate case conditional construct (3.9.4.3)
 * ----------------------------------------------------------------------- */
int
eval_case(struct eval* e, struct ncase* ncase) {
  union node *node, *pat;
  int ret = 0;

  stralloc word;
  stralloc pattern;
  stralloc_init(&word);
  stralloc_init(&pattern);

  if(ncase->word) {
    /* Apply tilde expansion to case word (POSIX 2.9.4.2 requires it);
       it rewrites the word, so only a word that has one gets a copy. */
    if(expand_tilde_needed(ncase->word)) {
      union node* word_copy = tree_copy(ncase->word);

      expand_tilde_word(word_copy);
      expand_catsa(word_copy, &word, X_NOSPLIT);
      tree_free(word_copy);
    } else {
      expand_catsa(ncase->word, &word, X_NOSPLIT);
    }
  }

  stralloc_nul(&word);

  if(EVAL_UNWINDING()) {
    stralloc_free(&word);
    return 1;
  }

  if(e->flags & E_PRINT) {
    eval_print_prefix(e, fd_err->w);

    buffer_puts(fd_err->w, "case ");
    tree_print(ncase->word, fd_err->w);
    buffer_puts(fd_err->w, " in");
    buffer_putnlflush(fd_err->w);
  }

  for(node = ncase->list; node; node = node->next) {
    for(pat = node->ncasenode.pats; pat; pat = pat->next) {
      /* the pattern gets tilde expansion too, on a private copy */
      if(expand_tilde_needed(pat)) {
        union node* pat_copy = tree_copy(pat);

        expand_tilde_word(pat_copy);
        expand_catsa(pat_copy, &pattern, X_NOSPLIT | X_PATTERN);
        tree_free(pat_copy);
      } else {
        expand_catsa(pat, &pattern, X_NOSPLIT | X_PATTERN);
      }

      stralloc_nul(&pattern);

      int fnm_flags = locale_is_utf8() ? PATH_FNM_UTF8 : 0;

      if(EVAL_UNWINDING()) {
        stralloc_free(&pattern);
        stralloc_free(&word);
        return 1;
      }

      /* unlike pathname expansion (globbing), case-statement pattern
         matching has no "leading dot must be matched explicitly"
         rule -- POSIX 2.9.4.3 draws case's matching straight from
         2.13.1 (pattern matching notation) rather than 2.13.3
         (pathname expansion, where FNM_PERIOD-style hiding applies),
         so a scrutinee value that happens to start with "." (e.g.
         ${var} holding a literal "." or "..") must still match a
         plain "*"/"?" pattern like any other character. Passing
         SH_FNM_PERIOD here made every case statement whose word
         started with "." fail to match any pattern that didn't
         itself start with a literal "." -- including "*", the
         universal fallback (case-pattern-bracket-quote-stripping's
         repro looked like a bracket/quoting bug but reduces to this
         same root cause: "*") never matched a leading-dot word
         either). */
      if(path_fnmatch(pattern.s, pattern.len, word.s, word.len, fnm_flags) == 0) {
        TRACE(TRACE_EVAL, "case.match", trace_str("word", word.s), trace_str("pattern", pattern.s));
        stralloc_free(&pattern);
        stralloc_free(&word);
        return eval_case_body(e, node);
      }

      stralloc_zero(&pattern);
    }
  }

  TRACE(TRACE_EVAL, "case.nomatch", trace_str("word", word.s));

  stralloc_free(&pattern);
  stralloc_free(&word);

  return ret;
}
