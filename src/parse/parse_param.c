#include "../features.h"
#include "../expand.h"
#include "../parse.h"
#include "../source.h"
#include "../tree.h"
#include "../../lib/scan.h"

/* parse parameter substitutions
 * ----------------------------------------------------------------------- */
int
parse_param(struct parser* p) {
  char c;
  int braces = 0, op, patsub = 0;
  struct parser newp;
  struct nargparam* param;
  stralloc varname = {NULL, 0, 0};

  if(source_peek(&c) <= 0)
    return -1;

  if(c == '{') {
    braces++;
    parse_skip(p);
  }

  /* link in a new node: reuse an empty N_ARGSTR node in place instead of
     allocating a fresh one, but only when it's the parser's own
     unquoted "nothing here yet" placeholder -- a quoted empty node
     (e.g. '' right before "$a") carries real quoting state that must
     not be discarded by overwriting it. */
  if(p->node && p->node->id == N_ARGSTR && p->node->nargstr.len == 0 && !(p->node->nargstr.flag & S_TABLE))
    p->node->id = N_ARGPARAM;
  else
    parse_newnode(p, N_ARGPARAM);

  param = &p->node->nargparam;

  param->flag = p->quot;
  param->name = NULL;
  param->word = NULL;

  /* captured here, before source_get() below consumes the name's first
     character -- start of the name, not one character into it. */
  param->loc = source->position;

  if(source_get(&c) <= 0)
    return -1;

  /* '#' as the first char inside ${} is the string-length operator
     only if followed by a valid parameter char; if it's instead an
     expansion modifier (-, +, =, ?, :), '#' is the parameter name
     itself (e.g. ${#-default}). */
  if(c == '#' && braces) {
    char nextc;

    char after;

    /* "${#?}" and "${#-}": length of $? and $-; "${#-w}" and "${#?w}" stay $# with an operator */
    if(source_peek(&nextc) > 0 && parse_isparam(nextc) &&
       ((nextc != '-' && nextc != '+' && nextc != '=' && nextc != '?' && nextc != ':') ||
        ((nextc == '-' || nextc == '?') && source_peekn(&after, 1) > 0 && after == '}'))) {
      param->flag |= S_STRLEN;
      source_get(&c);
    }
  }

  /* check for special arguments */
  switch(c) {
    case '#': param->flag |= S_ARGC; break;
    case '*': param->flag |= S_ARGV; break;
    case '@': param->flag |= S_ARGVS; break;
    case '?': param->flag |= S_EXITCODE; break;
    case '-': param->flag |= S_FLAGS; break;
    case '!': param->flag |= S_BGEXCODE; break;
    case '$': param->flag |= S_PID; break;
  }

  /* add the first char to the varname */
  stralloc_catc(&varname, c);
  stralloc_nul(&varname);

  if(!(param->flag & S_SPECIAL)) {
    /* check if it is numeric, if so assume S_ARG */
    if(parse_isdigit(c)) {
      param->flag |= S_ARG;

      /* now get the complete parameter number */
      if(braces) {
        while(source_peek(&c) > 0 && parse_isdigit(c)) {
          stralloc_catc(&varname, c);
          parse_skip(p);
        }
      }
    } else {
      /* now get the complete variable name */
      while(source_peek(&c) > 0 && parse_isname(c, varname.len)) {
        stralloc_catc(&varname, c);
        parse_skip(p);
      }
    }
  }

  stralloc_nul(&varname);

  /* scan parameter number on S_ARG */
  if(param->flag & S_ARG) {
    param->numb = 0;
    scan_uint(varname.s, (unsigned int*)&param->numb);
  }

  param->name = varname.s;

  /* skip whitespace if inside braces (unusual), otherwise return */
  if(!braces)
    return 0;

  while(source_peek(&c) && parse_isspace(c))
    parse_skip(p);

  /* "${x" and nothing after it */
  if(source_peek(&c) <= 0) {
    p->tok = T_EOF;
    parse_error(p, 0);
    stralloc_free(&varname);
    return -1;
  }

  /* done parsing? */
  if(c == '}') {
    parse_skip(p);
    return 0;
  }

  /* check for remove prefix/suffix pattern */
  if(c == '%' || c == '#') {
    char nextc;
    param->flag |= (c == '%') ? S_RSSFX : S_RSPFX;

    if(source_next(&nextc) > 0 && nextc == c) {
      param->flag += (1 << 8);
      parse_skip(p);
    }
  }
#if WITH_PARAM_REPLACE
  else if(c == '/') {
    char nextc;

    patsub = P_PATSUB;
    param->flag |= S_REPLACE;

    if(source_next(&nextc) > 0 && (nextc == '/' || nextc == '#' || nextc == '%')) {
      param->flag &= ~S_VAR;
      param->flag |= nextc == '/' ? S_REPLACEALL : nextc == '#' ? S_REPLPFX : S_REPLSFX;
      patsub |= nextc == '/' ? P_PATLEAD : 0;
      parse_skip(p);
    }
  }
#endif
  /* check for the other substitution stuff */
  else {
    /* : before -, =, ?, + means take care of set but null and not only of unset
     */
    if(c == ':') {
      param->flag |= S_NULL;
      source_next(&c);
    }

    switch(c) {
      case '-':
        param->flag |= S_DEFAULT;
        param->flag |= S_DASH;
        parse_skip(p);
        break;
      case '=':
        param->flag |= S_ASGNDEF;
        parse_skip(p);
        break;
      case '?':
        param->flag |= S_ERRNULL;
        parse_skip(p);
        break;
      case '+':
        param->flag |= S_ALTERNAT;
        parse_skip(p);
        break;
      default:
#if WITH_PARAM_RANGE
        if(param->flag & S_NULL) {
          param->flag &= ~S_NULL;
          param->flag |= S_RANGE;
          break;
        }
#endif
        /* "${x^^}", "${!x}", "${a[0]}" */
        parse_badsubst(p);
        return -1;
    }
  }

  if(p->node && p->node->id == N_ARGPARAM) {
    if(p->flags & P_ARITH)
      param->flag |= S_ARITH;
  }

  /* return now if we don't have a variable */
  /*  if((param->flag & S_SPECIAL))
    {
      if(braces)
        while(source_get(&c) > 0 && c != '}');

      return 0;
    }*/

  /* a #/% pattern keeps unquoted rules: "${v#'*'}" quotes the star */
  op = param->flag & S_VAR;
  parse_init(&newp, P_SUBSTW | patsub | (p->quot == Q_DQUOTED && !patsub && (op < S_RSSFX || op > S_RLPFX) ? P_DQSUBST : 0));
  parse_word(&newp);

  p->node->nargparam.word = parse_getarg(&newp);

#if WITH_PARAM_REPLACE
  if(patsub) {
    union node* pat = p->node->nargparam.word;

    /* "${x/#/word}": an empty pattern is still a node */
    if(!pat)
      p->node->nargparam.word = pat = tree_newnode(N_ARG);

    /* the pattern ended at a "/": the replacement follows */
    if(!(newp.flags & P_PATSUB)) {
      newp.flags &= ~P_PATLEAD;
      parse_word(&newp);
      pat->next = parse_getarg(&newp);
    }
  }
#endif
  stralloc_free(&newp.sa);

  return 0;
}
