#include "../ast.h"
#include "../tree.h"

/* one top-level command per line, each a complete one-line document
 * ----------------------------------------------------------------------- */
void
ast_ndjson(struct ast* a, union node* list) {
  int indent = a->j.indent;
  union node* node;
  size_t i = 0;

  a->j.indent = 0;

  for(node = list; node; node = node->next, i++) {
    ast_comments(a, list, i, 1);
    ast_node(a, node);
    buffer_putc(a->j.b, '\n');
    buffer_flush(a->j.b);
  }

  ast_comments(a, list, i, 1);
  a->j.indent = indent;
}
