#include "../harness.h"
#include "../parse.h"

#ifdef AST_HARNESS
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../../lib/str.h"

#include "../ast.h"
#include <unistd.h>

/* the text of a word when it is plain literal parts, else NULL */
static const char*
word_text(union node* w, stralloc* sa) {
  union node* p;

  if(!w || w->id != N_ARG)
    return NULL;

  stralloc_zero(sa);

  for(p = w->narg.list; p; p = p->next) {
    if(p->id != N_ARGSTR)
      return NULL;
    stralloc_catb(sa, p->nargstr.s, p->nargstr.len);
  }

  stralloc_nul(sa);
  return sa->s;
}

/* rm with a recursive flag (-r -R -rf --recursive) and the root directory
 * or all its entries (slash, slash-star) as operand */
static int
is_rm_root(union node* c) {
  stralloc t;
  const char* s;
  union node* w;
  int rec = 0, root = 0;

  stralloc_init(&t);

  if((s = word_text(c->ncmd.args, &t)) && (str_equal(s, "rm") || str_equal(s, "/bin/rm") || str_equal(s, "/usr/bin/rm"))) {
    for(w = c->ncmd.args->next; w && (s = word_text(w, &t)); w = w->next) {
      if(s[0] == '-' && s[1] != '-') {
        if(s[str_chr(s, 'r')] || s[str_chr(s, 'R')])
          rec = 1;
      } else if(str_equal(s, "--recursive")) {
        rec = 1;
      } else if(str_equal(s, "/") || str_equal(s, "/*")) {
        root = 1;
      }
    }
  }

  stralloc_free(&t);
  return rec && root;
}

/* block c: report its text, then make it ":" with no operands */
static void
block(union node* c, stralloc* reasons) {
  union node* next = c->next;

  c->next = NULL;
  tree_cat(c, reasons);
  c->next = next;
  stralloc_0(reasons);
  stralloc_cats(reasons, "recursive flag on root");
  stralloc_0(reasons);

  /* the word "rm" becomes ":", the operands go; the tree is never freed, so a literal is safe */
  c->ncmd.args->narg.list->nargstr.s = (char*)":";
  c->ncmd.args->narg.list->nargstr.len = 1;
  c->ncmd.args->narg.list->next = NULL;
  c->ncmd.args->next = NULL;
}

/* walk every command reachable through lists, pipelines, and-or, groups and loops */
int
harness_scan(union node* list, stralloc* reasons) {
  int n = 0;

  for(; list; list = list->next) {
    switch(list->id) {
      case N_SIMPLECMD:
        if(is_rm_root(list)) {
          block(list, reasons);
          n++;
        }
        break;
      case N_PIPELINE: n += harness_scan(list->npipe.cmds, reasons); break;
      case N_AND:
      case N_OR: n += harness_scan(list->nandor.left, reasons) + harness_scan(list->nandor.right, reasons); break;
      case N_NOT:
      case N_TIME: n += harness_scan(list->nnot.pipeline, reasons); break;
      case N_LIST: n += harness_scan(list->nlist.cmds, reasons); break;
      case N_SUBSHELL:
      case N_BRACEGROUP: n += harness_scan(list->nlist.cmds, reasons); break;
      case N_FOR: n += harness_scan(list->nfor.cmds, reasons); break;
      case N_CASE: n += harness_scan(list->ncase.list, reasons); break;
      case N_CASENODE: n += harness_scan(list->ncasenode.cmds, reasons); break;
      case N_IF: n += harness_scan(list->nif.test, reasons) + harness_scan(list->nif.cmd0, reasons) + harness_scan(list->nif.cmd1, reasons); break;
      case N_WHILE:
      case N_UNTIL: n += harness_scan(list->nloop.test, reasons) + harness_scan(list->nloop.cmds, reasons); break;
      case N_FUNCTION: n += harness_scan(list->nfunc.body, reasons); break;
      default: break;
    }
  }

  return n;
}

/* the harness verdict as one minified JSON object, written to b (no RS prefix, no newline).
 *
 *   buffer*           b        destination
 *   union node*       list     the tree after harness_scan()
 *   const stralloc*   reasons  "command\0reason\0" pairs from harness_scan(); empty = nothing blocked
 *   const stralloc*   text     tree_cat() of list, the script that runs on approval (unused when nothing blocked)
 *
 * blocked:  {"harness":"confirm","ast":[..],"blocked":[{"command":"..","reason":".."}],"script":".."}
 * nothing:  {"harness":"ok","ast":[..]}
 * ----------------------------------------------------------------------- */
void
harness_json(buffer* b, union node* list, const stralloc* reasons, const stralloc* text) {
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

/* --json-mode: no notes of the harness itself on stderr */
int ast_json_mode;

/* wait for one line on the control channel (raw read(2): a buffered one would
 * swallow stdin that belongs to the script). 1 for "y", else 0, EOF included.
 * ----------------------------------------------------------------------- */
static int
approved(void) {
  char c, first = 0;

  while(read(STDIN_FILENO, &c, 1) == 1) {
    if(c == '\n')
      break;
    if(!first)
      first = c;
  }

  return first == 'y';
}

/* "--ast-harness -c SCRIPT": parse, run the default visitors and, when they
 * blocked something, print
 *
 *   \x1e{"harness":"confirm","ast":[..],"blocked":[".."],"script":".."}
 *
 * and wait for y/n; then run the (transformed) script
 * ----------------------------------------------------------------------- */
void
harness_run(void) {
  union node* list = parse_program();
  stralloc reasons, text;
  int blocked;

  stralloc_init(&reasons);
  stralloc_init(&text);
  blocked = harness_scan(list, &reasons);

  if(blocked) {
    tree_cat(list, &text);

    buffer_putc(fd_out->w, 0x1e);
    harness_json(fd_out->w, list, &reasons, &text);
    buffer_putc(fd_out->w, '\n');
    buffer_flush(fd_out->w);

    if(!approved()) {
      if(!ast_json_mode) {
        buffer_puts(fd_err->w, "ast-harness: not run, rejected\n");
        buffer_flush(fd_err->w);
      }
      sh->exitcode = 1;
      return;
    }
  }

  if(list) {
    struct eval e;

    eval_push(&e, E_JCTL);
    eval_tree(&e, list, E_ROOT | E_LIST);
    sh->exitcode = eval_pop(&e);
  }
}
#endif
