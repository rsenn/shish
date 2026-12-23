#include "../harness.h"

#ifdef HARNESS_MODE
#include "../builtin.h"
#include "../eval.h"
#include "../expand.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../parse.h"
#include "../sh.h"
#include "../source.h"
#include "../tree.h"
#include "../var.h"
#include "../vartab.h"
#include "../../lib/shell.h"
#include "../../lib/str.h"
#include "../../lib/buffer.h"
#include <fcntl.h>
#include <unistd.h>

static int harness_syntax;

static void
syntax_hook(int code) {
  (void)code;
  harness_syntax = 1;
}

/* run the parsed message with the commands the prompt allows; its output goes to the controller */
static int
run(union node* script) {
  struct eval e;
  union node* n;
  int was = harness_swap(1), out, err, status = 0, exitcode = sh->exitcode;

  buffer_flush(fd_out->w);
  buffer_flush(fd_err->w);
  out = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, HARNESS_FD + 8);
  err = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, HARNESS_FD + 8);
  dup2(harness_control_fd, STDOUT_FILENO);
  dup2(harness_control_fd, STDERR_FILENO);
  harness_restricted = 1;

  eval_push(&e, 0);

  for(n = script; n && !EVAL_UNWINDING(); n = n->next)
    status = eval_tree(&e, n, 0);

  eval_pop(&e);
  harness_restricted = 0;

  buffer_flush(fd_out->w);
  buffer_flush(fd_err->w);
  dup2(out, STDOUT_FILENO);
  dup2(err, STDERR_FILENO);
  close(out);
  close(err);

  sh->exitcode = exitcode;
  harness_swap(was);
  return status ? -1 : 0;
}

int
harness_apply(const char* s, size_t len) {
  struct fd fd;
  struct source src;
  struct parser p;
  union node *script = NULL, **nptr = &script, *n;
  void (*hook)(int) = parse_exit_hook;
  struct alias* aliases = alias_scan.list;
  int ret = 0;

  /* the script's aliases must not rewrite what the controller says */
  alias_scan.list = NULL;
  parse_exit_hook = syntax_hook;
  harness_syntax = 0;
  source_buffer(&src, &fd, s, len);
  parse_init(&p, P_DEFAULT);

  while(!harness_syntax) {
    p.pushback = 0;

    if(parse_gettok(&p, P_DEFAULT) & T_EOF)
      break;

    p.pushback++;
    nptr = tree_append(nptr, parse_list(&p));

    if(!(p.tok & (T_NL | T_SEMI | T_BGND)) && p.tok != T_EOF) {
      parse_error(&p, 0);
      harness_syntax = 1;
    }
  }

  source_popfd(&fd);
  stralloc_free(&p.sa);
  parse_exit_hook = hook;
  parse_aborted = 0;
  alias_scan.list = aliases;

  /* a syntax error: nothing runs */
  if(harness_syntax)
    ret = -1;
  else
    ret = run(script);

  if(script)
    tree_free(script);

  return ret;
}
#endif
