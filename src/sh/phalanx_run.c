#include "shutil.h"

#ifdef PHALANX_REACTOR
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../harness.h"
#include "../parse.h"
#include "../sh.h"
#include "../source.h"
#include "../../lib/buffer.h"
#include "../../lib/stralloc.h"

/* run one script in the persistent shell: check it, neutralise what the gate blocks (each blocked
 * command becomes ":"), run the result. Variables, functions and the cwd stay for the next call;
 * output goes to fd 1/2 as for any shell. A script that calls "exit" ends only this call.
 *
 *   const char*  script      shell text
 *   size_t       script_len  its length
 *   const char*  policy      0 = default; "mode neutralise|reject" lines are all this build enforces
 *   size_t       policy_len  its length
 *
 * returns the exit status (0..255), or PHALANX_SYNTAX / PHALANX_REJECTED / PHALANX_POLICY with
 * nothing run; shutil_error() then says why (syntax error: message, line, column). */
int
phalanx_run(const char* script, size_t script_len, const char* policy, size_t policy_len) {
  struct fd fd;
  struct source src;
  struct eval e;
  union node* list;
  stralloc reasons, text;
  int mode, blocked, status, j;

  phalanx_begin();

  if((mode = phalanx_mode(policy, policy ? policy_len : 0)) == PHALANX_UNSUPPORTED) {
    shutil_fail_at("policy not supported", 20, 0, 0);
    return PHALANX_POLICY;
  }

  /* the gate: parse once, only to scan; a syntax error leaves through the hook */
  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&src);
  fd_string(&fd, script, script_len);

  if(setjmp(shutil_syntax_error)) {
    source_popfd(&fd);
    return PHALANX_SYNTAX;
  }

  sh_errloc_set = 0; /* the diagnostic reports the parser's position, not a stale command's */
  list = sh_parse();
  source_popfd(&fd);

  stralloc_init(&reasons);
  stralloc_init(&text);

  if((blocked = sh_harness_scan(list, &reasons))) {
    if(mode == PHALANX_REJECT) {
      stralloc_free(&reasons);
      shutil_fail_at("blocked by policy", 17, 0, 0);
      return PHALANX_REJECTED;
    }

    sh_format(list, &text);
    script = text.s;
    script_len = text.len;
  }

  /* run: the same loop as "sh -c", under a root frame so that "exit" ends this call only */
  fd_push(&fd, STDSRC_FILENO, FD_READ);
  source_push(&src);
  fd_string(&fd, script, script_len);
  parse_exit_hook = sh_exit;

  eval_push(&e, E_ROOT);
  e.jump = 1;

  if((j = setjmp(e.jumpbuf)))
    e.exitcode = (short)(j >> 1);
  else {
    sh_loop();
    e.exitcode = (short)sh->exitcode;

    if(EVAL_UNWINDING() && eval_pending.target == &e) {
      e.exitcode = (short)eval_pending.value;
      eval_pending_clear();
    }
  }

  status = eval_pop(&e);
  sh->exitcode = status;
  parse_exit_hook = shutil_exit_hook;
  source_popfd(&fd);
  buffer_flush(fd_out->w);
  buffer_flush(fd_err->w);
  stralloc_free(&reasons);
  stralloc_free(&text);
  return status;
}
#endif
