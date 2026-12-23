#include "../ast.h"
#include "../tree.h"

/* ----------------------------------------------------------------------- */
void
ast_comments(struct ast* a, const union node* list, size_t index, int ndjson) {
  size_t i;

  for(i = 0; a->comments && i < a->comments->n; i++) {
    const struct tree_comment* c = &a->comments->v[i];

    if(!c->placed || c->list != list || c->index != index)
      continue;

    json_open(&a->j, '{');
    json_kstr(&a->j, "kind", "comment");
    ast_pos(a, &c->loc, c->len);
    json_key(&a->j, "stra");
    json_str(&a->j, c->str, c->len);
    json_close(&a->j, '}');

    if(ndjson) {
      buffer_putc(a->j.b, '\n');
      buffer_flush(a->j.b);
    }
  }
}
