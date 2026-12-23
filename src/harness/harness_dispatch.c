#include "../harness.h"

#ifdef HARNESS_MODE
#include "../eval.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../var.h"
#include "../vartab.h"
#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/buffer.h"
#include "../../lib/str.h"

int harness_pass;

extern union node* functions;

static union node*
function_body(const char* name) {
  union node* fn;

  for(fn = functions; fn; fn = (union node*)fn->nfunc.next)
    if(str_equal(fn->nfunc.name, name))
      return fn->nfunc.body;

  return NULL;
}

/* command_resolve NAME ARG...   REPLY=name   run name with ARG...
 *                               REPLY unset  handled, its status counts
 * ----------------------------------------------------------------------- */
int
harness_dispatch(int argc, char** argv, enum execflag flag) {
  struct command hook = {H_FUNCTION, {0}}, target = {H_FUNCTION, {0}};
  struct vartab vars;
  static char name_of_hook[] = HARNESS_HOOK;
  char** av = alloc((argc + 2) * sizeof(char*));
  char* name = NULL;
  const char* reply;
  int status, exitcode = sh->exitcode;
  size_t len;

  av[0] = name_of_hook;
  byte_copy(&av[1], (argc + 1) * sizeof(char*), argv);

  /* REPLY is the hook's own, not the script's */
  vartab_push(&vars, 1);
  var_setv("REPLY", "", 0, V_LOCAL);
  harness_swap(1);

  hook.fn = function_body(HARNESS_HOOK);
  status = exec_command(&hook, argc + 1, av, 0);

  if((reply = var_value("REPLY", &len)) && len)
    name = str_ndup(reply, len);

  /* a harness function named by REPLY runs as if it were built in; not under
     the name the script used, or "REPLY=$1" would hand it every one of them */
  target.fn = name && !str_equal(name, argv[0]) ? function_body(name) : NULL;

  if(!target.fn)
    harness_swap(0);

  vartab_pop(&vars);

  if(name && !EVAL_UNWINDING()) {
    av[1] = str_equal(name, argv[0]) ? argv[0] : name;
    sh->exitcode = exitcode;

    if(!target.fn)
      target = exec_hash(name, 0);

    if(target.ptr) {
      harness_pass = 1;
      status = exec_command(&target, argc, &av[1], flag);
    } else {
      sh_msg(name);
      buffer_puts(fd_err->w, ": not found");
      buffer_putnlflush(fd_err->w);
      status = EXIT_NOTFOUND;
    }
  }

  harness_swap(0);
  alloc_free(name);
  alloc_free(av);
  return status;
}
#endif
