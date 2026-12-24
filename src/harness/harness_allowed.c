#include "../harness.h"

#ifdef HARNESS_MODE
#include "../exec.h"
#include "../fd.h"
#include "../fdtable.h"
#include "../../lib/buffer.h"
#include "../../lib/str.h"

int harness_restricted;

/* the builtins of the harness prompt; functions it defined are its own */
static const char* const harness_builtins[] = {
    "alias",  "break", "command", "dump",   "eval", "exit", "export", "hash",   "help",  "local", "readonly",
    "return", "shift", ".",       "source", "trap", "true", "type",   "ulimit", "umask", "unset", 0,
};

/* may the prompt run this command? "set" only as "set -o" / "set +o" */
int
harness_allowed(const struct command* cmd, char** argv) {
  const char* const* b;

  if(cmd->id == H_FUNCTION)
    return 1;

  if(cmd->id == H_PROGRAM || !argv || !argv[0])
    return 0;

  if(str_equal(argv[0], "set"))
    return argv[1] && (str_equal(argv[1], "-o") || str_equal(argv[1], "+o"));

  for(b = harness_builtins; *b; b++)
    if(str_equal(argv[0], *b))
      return 1;

  return 0;
}

int
harness_refuse(char** argv) {
  buffer_putm_internal(fd_err->w,
                       argv && argv[0] ? argv[0] : "",
                       ": not allowed at the harness prompt\n",
                       NULL);
  buffer_flush(fd_err->w);
  return 126;
}
#endif
