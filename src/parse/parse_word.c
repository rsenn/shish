#include "../parse.h"
#include "../../lib/scan.h"
#include "../source.h"
#include "../tree.h"

/* parse a word token
 * ----------------------------------------------------------------------- */
int
parse_word(struct parser* p) {
  char c;
  int eof = 0;

  /* if there is still a tree from the last call then remove it */
  if(p->tree)
    tree_free(p->tree);

  p->tree = NULL;
  p->node = NULL;
  p->quot = Q_UNQUOTED;
  p->tokstart = source->position;
  if(!alias_scan.tokskips_set) {
    alias_scan.tokskips = source_skips;
    alias_scan.tokskips_set = 1;
  }

  /* initialize string data */
  stralloc_zero(&p->sa);

  p->tok = T_NAME;

  for(;;) {
    if(source_peek(&c) <= 0) {
      eof = 1;
      break;
    }

    switch(p->quot) {
      case Q_DQUOTED:
        if(!parse_dquoted(p))
          continue;
        break;
      case Q_SQUOTED:
        if(!parse_squoted(p))
          continue;
        break;
      default: {
        int r = parse_unquoted(p);

        if(!r)
          continue;

        /* -1: the input ended in the middle of the word */
        eof |= r < 0;
        break;
      }
    }

    break;
  }

  /* end of input inside a quote is a syntax error (a here-document body ends there instead) */
  if(((p->quot != Q_UNQUOTED && !(p->flags & P_HERE)) || (eof && (p->flags & P_SUBSTW))) && !parse_aborted) {
    p->tok = T_EOF;
    parse_error(p, 0);
    return p->tok;
  }

  /* mirror parse_unquoted()'s delimiter-branch keyword check: a
     keyword is normally recognized when a following delimiter char is
     peeked, before parse_string() below clears p->sa. At true
     end-of-input there's no delimiter to peek, so check here instead. */
  if(p->quot == Q_UNQUOTED && !(p->flags & P_NOKEYWD) && !p->tree && p->sa.s)
    parse_keyword(p);

  parse_string(p, 0);
  return p->tok;
}
