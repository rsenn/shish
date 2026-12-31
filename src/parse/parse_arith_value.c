#include "../expand.h"
#include "../fd.h"
#include "../parse.h"
#include "../source.h"
#include "../tree.h"
#include "../../lib/uint16.h"
#include "../../lib/uint64.h"
#include "../../lib/fmt.h"
#include "../../lib/byte.h"
#include "../../lib/scan.h"
#include <assert.h>

typedef size_t scan_function(const char*, int64*);

/* parse arithmetic value
 * ----------------------------------------------------------------------- */
union node*
parse_arith_value(struct parser* p) {
  char c;
  uint16 digit, classes;
  int cclass = C_DIGIT;

  union node* node = NULL;

  if(source_peek(&c) <= 0)
    return NULL;

  if(c == '(')
    return parse_arith_paren(p);

  if(parse_isdigit(c)) {
    char x[FMT_LONG + 3];
    unsigned base = 10;
    size_t n = 0;
    int64 num = 0;
    int bad = 0;

    do {
      x[n++] = c;

      if(source_next(&c) <= 0)
        break;

      classes = parse_chartable[(int)(unsigned char)c];
      digit = !!(classes & cclass);

      /* "0x" is a prefix, its digits start over; a leading "0" alone is octal */
      if(n == 1 && base == 10 && x[0] == '0') {
        if(c == 'x' || c == 'X') {
          cclass = C_HEX;
          base = 16;
          n = 0;
          digit = source_next(&c) > 0 && (parse_chartable[(int)(unsigned char)c] & C_HEX);
        } else if(c >= '0' && c <= '7') {
          cclass = C_OCTAL;
          base = 8;
        }
      }
    } while(digit && n < FMT_LONG);

    /* "08", "019": kept as a word, so expanding it fails as x=08 does */
    if(x[0] == '0' && base != 16 && (base == 8 ? parse_isdigit(c) : n > 1)) {
      bad = 1;

      while(n < FMT_LONG && parse_isdigit(c)) {
        x[n++] = c;

        if(source_next(&c) <= 0)
          break;
      }
    }

    x[n] = '\0';

    /* "0$v", "1$v2": a number glued to a substitution is one word, expanded before it is read */
    if((c == '$' || bad) && n < FMT_LONG) {
      char c2;

      /* the word keeps the prefix: "0x$v" */
      if(base == 16) {
        byte_copyr(x + 2, n, x);
        x[0] = '0';
        x[1] = 'x';
        n += 2;
      }

      while(c == '$' && source_peekn(&c2, 1) > 0 && (parse_isparam(c2) || byte_chr("({", 2, c2) < 2)) {
        if(n) {
          stralloc_copyb(&p->sa, x, n);
          parse_string(p, 0);
          n = 0;
        }

        parse_subst(p);

        for(n = 0; n < FMT_LONG && source_peek(&c) > 0 && parse_isdigit(c); n++, source_next(&c))
          x[n] = c;
      }

      if(n) {
        stralloc_copyb(&p->sa, x, n);
        parse_string(p, 0);
      }

      node = tree_newnode(N_ARG);
      node->narg.list = p->tree;
      p->node = p->tree = NULL;
      return node;
    }

    switch(base) {
      case 8: scan_8longlong(x, (uint64*)&num); break;
      case 16: scan_xlonglong(x, (uint64*)&num); break;
      case 10:
      default: scan_longlong(x, &num); break;
    }

    node = tree_newnode(A_NUM);
    node->narithnum.num = num;
    node->narithnum.base = base;

    return node;
  }

  if(parse_isalpha(c) || c == '_' || c == '$') {
    /* a bare identifier ("i", "prev", ...) is always a valid
       arithmetic operand and needs no lookahead -- only "$" needs
       disambiguating, since it can start "$var"/"${var}" as well as
       "$(cmd)"/"$((expr))". */
    int ok = c != '$';

    if(!ok) {
      source_peekn(&c, 1);
      ok = parse_isparam(c) || byte_chr("({", 2, c) < 2;
    }

    if(ok) {
      parse_subst(p);
      node = p->tree;
      p->node = p->tree = NULL;

      if(node && node->id == N_ARGPARAM)
        node->nargparam.flag |= S_ARITH;
      return node;
    }
  }

  /* legacy backquoted command substitution ("`cmd`") is a valid
     arithmetic operand too, same as "$(cmd)" above. parse_bquoted()
     leaves its result in p->tree/p->node, same as parse_subst(). */
  if(c == '`') {
    if(parse_bquoted(p))
      return NULL;

    node = p->tree;
    p->node = p->tree = NULL;
    return node;
  }

  return NULL;
}
