#include "../ast.h"
#include "../expand.h"
#include "../tree.h"

/* a double-quoted substitution */
static int
ast_dqsubst(const union node* n) {
  return n && (n->id == N_ARGPARAM || n->id == N_ARGCMD || n->id == N_ARGARITH) && (n->nargparam.flag & S_TABLE) == S_DQUOTED;
}

/* the parser puts an empty double-quoted N_ARGSTR chunk before and after a substitution inside
 * double quotes only to carry quoting state; the substitution itself shows that bit, so such a
 * chunk is dropped here and rebuilt by tools reading the JSON back. Any other empty chunk is
 * something the script wrote ('' or "") and stays
 * ----------------------------------------------------------------------- */
static int
ast_placeholder(const union node* prev, const union node* node) {
  return node->id == N_ARGSTR && node->nargstr.len == 0 && node->nargstr.flag == S_DQUOTED && (ast_dqsubst(prev) || ast_dqsubst(node->next));
}

/* a node list as a JSON array; a lone placeholder is kept so the list is not empty
 * ----------------------------------------------------------------------- */
void
ast_list(struct ast* a, union node* list) {
  union node *node, *prev = NULL;
  size_t i = 0;

  json_open(&a->j, '[');

  for(node = list; node; prev = node, node = node->next, i++) {
    ast_comments(a, list, i, 0);

    if(!ast_placeholder(prev, node) || (node == list && !node->next))
      ast_node(a, node);
  }

  ast_comments(a, list, i, 0);
  json_close(&a->j, ']');
}
