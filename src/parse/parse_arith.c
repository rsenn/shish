#include "../trace.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../parse.h"
#include "../source.h"
#include "../tree.h"

/* parse arithmetic expression
 * ----------------------------------------------------------------------- */
int
parse_arith(struct parser* p) {
  union node* tree;
  struct parser subp;

  parse_skip(p);

  parse_init(&subp, P_ARITH | P_NOREDIR);

  tree = parse_arith_expr(&subp);

  /* "a, b": the loosest operator, kept as a ->next list in an A_PAREN */
  if(tree) {
    union node** nptr = &tree->next;
    char c;

    if(source_peek(&c) > 0 && c == ',') {
      union node* list = tree_newnode(A_PAREN);
      list->nargarith.tree = tree;

      do {
        parse_skip(&subp);

        if((*nptr = parse_arith_expr(&subp)) == NULL) {
          subp.tok = T_RP;
          parse_error(&subp, 0);
          tree_free(list);
          stralloc_free(&subp.sa);
          return -1;
        }

        nptr = &(*nptr)->next;
      } while(source_peek(&c) > 0 && c == ',');

      tree = list;
    }
  }

  if(tree) {
    TRACE(TRACE_PARSE, "arith", trace_kind("kind", tree->id));

    buffer_flush(fd_err->w);

    /* MUST be terminated with 2 right parentheses */
    if(!parse_expect(&subp, P_DEFAULT, T_RP, tree) || !parse_expect(&subp, P_DEFAULT, T_RP, tree)) {
      stralloc_free(&subp.sa);
      return -1;
    }

    stralloc_free(&subp.sa);

    parse_newnode(p, N_ARGARITH);
    p->node->nargarith.tree = tree;
    p->node->nargarith.flag = p->quot;

    return 0;
  }

  /* "$((" and nothing after it */
  {
    char c;

    if(source_peek(&c) <= 0) {
      subp.tok = T_EOF;
      parse_error(&subp, T_RP);
    }
  }

  stralloc_free(&subp.sa);
  return -1;
}
