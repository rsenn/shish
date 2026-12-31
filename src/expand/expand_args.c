#include "../expand.h"
#include "../eval.h"
#include "../tree.h"
#include "../fd.h"
#include "../parse.h"
#include "../sh.h"
#include "../../lib/byte.h"

/* fields of all expansions, one command's worth at a time; the caller rewinds it */
arena expand_arena = {NULL, NULL, NULL, NULL, &arena_heap, 8192};

int expand_error = 0;

/* word is only empty literals and quoted plain $@, and there are no
 * positional parameters: "$@" -> zero fields, not one empty field
 * (""$@ and $@"" stay one empty field)
 * ----------------------------------------------------------------------- */
static int
expand_is_empty_at(union node* word) {
  union node* sub;
  int at = 0;

  if(sh->arg.c || !word || word->id != N_ARG)
    return 0;

  for(sub = word->narg.list; sub; sub = sub->next) {
    if(sub->id == N_ARGSTR && sub->nargstr.len == 0 && !(sub->nargstr.flag & S_QUOTEDEMPTY) &&
       (sub->nargstr.flag & S_TABLE) != S_SQUOTED)
      continue;

    if(sub->id == N_ARGPARAM && (sub->nargparam.flag & (S_SPECIAL | S_VAR)) == S_ARGVS &&
       (sub->nargparam.flag & S_TABLE) == S_DQUOTED && !(sub->nargparam.flag & S_STRLEN) && !sub->nargparam.word) {
      at = 1;
      continue;
    }

    return 0;
  }

  return at;
}

/* the unquoted literal text of a word's first part, or NULL */
static const char*
expand_lead(union node* word, size_t* len) {
  union node* sub = word && word->id == N_ARG ? word->narg.list : NULL;

  if(!sub || sub->id != N_ARGSTR || (sub->nargstr.flag & S_TABLE))
    return NULL;

  *len = sub->nargstr.len;
  return sub->nargstr.s;
}

/* is word "export" or "readonly" or "local"? These are declaration utilities: the value
 * of a "name=value" argument is not field split ("export a=$x" with x="1 2" keeps "1 2")
 * ----------------------------------------------------------------------- */
static int
expand_is_decl_word(union node* word) {
  size_t n;
  const char* s = expand_lead(word, &n);

  return s && word->narg.list->next == NULL &&
         ((n == 6 && !byte_diff(s, 6, "export")) || (n == 8 && !byte_diff(s, 8, "readonly")) ||
          (n == 5 && !byte_diff(s, 5, "local")));
}

/* is word "command" with its options? Returns 1 if the word is "command" and
 * not a describing option (-v, -V). "command -p export" is a declaration utility. */
static int
expand_is_command(union node* word) {
  size_t n;
  const char* s = expand_lead(word, &n);
  return s && n == 7 && !byte_diff(s, 7, "command") && word->narg.list->next == NULL;
}

/* is args a declaration utility? Handles: export, readonly, local, command [-p] export,
 * command [-p] readonly, command [-p] local, and nested command. */
static int
expand_is_declaration(union node* args) {
  union node* arg = args;
  int seen_p = 0;

  for(; arg; arg = arg->next) {
    if(expand_is_decl_word(arg))
      return 1;

    if(expand_is_command(arg))
      continue;

    if(seen_p)
      return 0;

    size_t n;
    const char* s = expand_lead(arg, &n);

    if(s && n == 2 && s[0] == '-' && s[1] == 'p')
      seen_p = 1;
    else
      return 0;
  }

  return 0;
}

/* does word start with an unquoted "name=" ? */
static int
expand_is_assignment(union node* word) {
  size_t i, n;
  const char* s = expand_lead(word, &n);

  for(i = 0; s && i < n; i++)
    if(s[i] == '=')
      return i > 0;
    else if(!parse_isname(s[i], i))
      return 0;

  return 0;
}

/* 1 if any assignment word after a declaration utility needs tilde expansion */
static int
expand_tilde_decl_needed(union node* args) {
  union node* arg;

  for(arg = args; arg; arg = arg->next)
    if(expand_is_declaration(arg))
      break;

  if(!arg)
    return 0;

  for(arg = arg->next; arg; arg = arg->next)
    if(expand_is_assignment(arg) && expand_tilde_assign_needed(arg))
      return 1;

  return 0;
}
/* expand all arguments of an argument list into wl, one word after the other
 * returns the number of fields the words added
 * ----------------------------------------------------------------------- */
int
expand_args(union node* args, wordlist* wl, int flags) {
  union node *arg, *owned;
  int ret = 0, copied;

  wl->noglob = sh->opts.noglob;

  /* args is the permanent parsed command tree, reused on every
     execution -- brace/tilde expansion rewrite word text/structure,
     so they must only touch a private, disposable copy. Only words
     they might rewrite need one; expand_arg() itself never writes. */
  for(arg = args; arg; arg = arg->next)
    if(expand_brace_needed(arg) || expand_tilde_needed(arg))
      break;

  if(!arg)
    arg = expand_tilde_decl_needed(args) ? args : NULL;

  owned = arg ? expand_brace_args(tree_copy(args)) : args;
  copied = arg != NULL;

  for(arg = owned; arg; arg = arg->next) {
    int wflags = flags;

    if(expand_is_empty_at(arg))
      continue;

    if(arg != owned && expand_is_declaration(owned) && expand_is_assignment(arg))
      wflags |= X_NOSPLIT;

    if(copied) {
      if(expand_tilde_needed(arg))
        expand_tilde_word(arg);
      else if(arg != owned && expand_is_declaration(owned) && expand_is_assignment(arg))
        expand_tilde_assign(arg);
    }

    expand_arg(arg->narg.list, wl, wflags);
    ret += wordlist_close(wl);

    if(EVAL_UNWINDING())
      break;
  }

  if(copied && owned)
    tree_free(owned);

  return ret;
}
