#include "../parse.h"
#include "../source.h"
#include "../tree.h"

/* parse arithmetic unary expression
 * ----------------------------------------------------------------------- */
union node*
parse_arith_unary(struct parser* p) {
  union node *node = 0, *unary;
  enum kind n;
  char c, c2 = 0;

  if(source_peek(&c) <= 0)
    return 0;

  if((c == '+' || c == '-')) {
    if(source_peekn(&c2, 1) <= 0)
      return 0;
  }

  switch(c) {
    case '!': n = A_NOT; break;
    case '~': n = A_BNOT; break;
    case '-': n = c2 == '-' ? A_PREDECR : A_UNARYMINUS; break;
    case '+': n = c2 == '+' ? A_PREINCR : A_UNARYPLUS; break;
    default: {
      if((node = parse_arith_value(p))) {
        if(source_peek(&c) > 0 && (c == '+' || c == '-')) {
          if(source_peekn(&c2, 1) > 0 && c2 == c) {
            /* "x++" and "x--": the value just parsed is the operand */
            unary = tree_newnode(c == '-' ? A_POSTDECR : A_POSTINCR);
            unary->narithunary.node = node;
            parse_skip(p);
            parse_skip(p);
            parse_skipspace(p);
            return unary;
          }
        }
      }

      return node;
    }
  }

  if(c == c2)
    parse_skip(p);

  parse_skip(p);
  parse_skipspace(p);

  unary = tree_newnode(n);

  /* a sign/logical/bitwise unary op's operand can itself be another
     unary expression ("-+-2", "!!x") and must recurse; prefix ++/--
     need an assignable lvalue, which only parse_arith_value() parses. */
  unary->narithunary.node = (n == A_PREINCR || n == A_PREDECR) ? parse_arith_value(p) : parse_arith_unary(p);

  return unary;
}
