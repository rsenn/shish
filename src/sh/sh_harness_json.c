#include "../harness.h"

#ifdef AST_HARNESS
#include "../ast.h"
#include "../../lib/str.h"

/* the harness verdict as one minified JSON object, written to b (no RS prefix, no newline).
 *
 *   buffer*           b        destination
 *   union node*       list     the tree after sh_harness_scan()
 *   const stralloc*   reasons  "command\0reason\0" pairs from sh_harness_scan(); empty = nothing blocked
 *   const stralloc*   text     sh_format() of list, the script that runs on approval (unused when nothing blocked)
 *
 * blocked:  {"harness":"confirm","ast":[..],"blocked":[{"command":"..","reason":".."}],"script":".."}
 * nothing:  {"harness":"ok","ast":[..]}
 * ----------------------------------------------------------------------- */
void
sh_harness_json(buffer* b, union node* list, const stralloc* reasons, const stralloc* text) {
  struct ast a;
  size_t i;

  ast_init(&a, b, 0);
  a.loc = 0;
  a.range = 1;
  a.j.minify = 1;

  json_open(&a.j, '{');
  json_kstr(&a.j, "harness", reasons->len ? "confirm" : "ok");
  json_key(&a.j, "ast");
  ast_list(&a, list);

  if(reasons->len) {
    json_key(&a.j, "blocked");
    json_open(&a.j, '[');

    for(i = 0; i < reasons->len;) {
      size_t c = str_len(reasons->s + i), r = str_len(reasons->s + i + c + 1);

      json_open(&a.j, '{');
      json_key(&a.j, "command");
      json_str(&a.j, reasons->s + i, c);
      json_key(&a.j, "reason");
      json_str(&a.j, reasons->s + i + c + 1, r);
      json_close(&a.j, '}');
      i += c + r + 2;
    }

    json_close(&a.j, ']');
    json_key(&a.j, "script");
    json_str(&a.j, text->s, text->len);
  }

  json_close(&a.j, '}');
}
#endif
