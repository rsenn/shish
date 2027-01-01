#include "../features.h"
#include "../parse.h"
#include "../source.h"
#include "../tree.h"

/* "((" opens arithmetic only if its inner "(" closes with "))" */
static int
parse_subst_arith(void) {
  unsigned n, depth = 1;
  char ch, quote = 0;

  /* source_peekn() returns the bytes buffered, also past the end: stop there */
  for(n = 2; source_peekn(&ch, n) > (int)n; n++) {
    if(ch == '\\' && quote != '\'')
      n++;
    else if(quote) {
      if(ch == quote)
        quote = 0;
    } else if(ch == '\'' || ch == '"')
      quote = ch;
    else if(ch == '(')
      depth++;
    else if(ch == ')' && --depth == 0)
      return source_peekn(&ch, n + 1) <= (int)n + 1 || ch == ')';
  }

  return 1;
}

int
parse_subst(struct parser* p) {
  char c[3];
  int ret = 0;

  if(source_peek(&c[0]) <= 0)
    return -1;

  if(c[0] == '$')
    source_next(&c[0]);

  if(c[0] == '(') {
    if(source_peekn(&c[1], 1) <= 0) {
      p->tok = T_EOF;
      parse_error(p, T_RP);
      return -1;
    }

    if(c[1] == '(' && parse_subst_arith()) {
      source_skip();
      return parse_arith(p);
    }

    return parse_bquoted(p);
  } else if(parse_isparam(c[0]) || c[0] == '{') {
    return parse_param(p);
  }

#if WITH_POSIX_2024
  /* $'...' (ANSI-C quoting) is only special outside of double quotes:
     "$'...'" is literal text there. */
  if(c[0] == '\'' && p->quot != Q_DQUOTED) {
    source_skip();
    return parse_ansiquoted(p);
  }
#endif

  stralloc_catc(&p->sa, '$');
  return ret;
}
