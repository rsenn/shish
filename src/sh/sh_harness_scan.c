#include "../harness.h"

#ifdef AST_HARNESS
#include "../../lib/str.h"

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
  sh_format(c, reasons);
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
sh_harness_scan(union node* list, stralloc* reasons) {
  int n = 0;

  for(; list; list = list->next) {
    switch(list->id) {
      case N_SIMPLECMD:
        if(is_rm_root(list)) {
          block(list, reasons);
          n++;
        }
        break;
      case N_PIPELINE: n += sh_harness_scan(list->npipe.cmds, reasons); break;
      case N_AND:
      case N_OR: n += sh_harness_scan(list->nandor.left, reasons) + sh_harness_scan(list->nandor.right, reasons); break;
      case N_NOT:
      case N_TIME: n += sh_harness_scan(list->nnot.pipeline, reasons); break;
      case N_LIST: n += sh_harness_scan(list->nlist.cmds, reasons); break;
      case N_SUBSHELL:
      case N_BRACEGROUP: n += sh_harness_scan(list->ngrp.cmds, reasons); break;
      case N_FOR: n += sh_harness_scan(list->nfor.cmds, reasons); break;
      case N_CASE: n += sh_harness_scan(list->ncase.list, reasons); break;
      case N_CASENODE: n += sh_harness_scan(list->ncasenode.cmds, reasons); break;
      case N_IF: n += sh_harness_scan(list->nif.test, reasons) + sh_harness_scan(list->nif.cmd0, reasons) + sh_harness_scan(list->nif.cmd1, reasons); break;
      case N_WHILE:
      case N_UNTIL: n += sh_harness_scan(list->nloop.test, reasons) + sh_harness_scan(list->nloop.cmds, reasons); break;
      case N_FUNCTION: n += sh_harness_scan(list->nfunc.body, reasons); break;
      default: break;
    }
  }

  return n;
}
#endif
