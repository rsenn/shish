#include "builtin_config.h"

#if BUILTIN_MKFIFO

#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../lib/shell.h"
#include "../../../lib/scan.h"
#include "../../../lib/str.h"
#include "../../../lib/windoze.h"
#include "../../../lib/unix.h"
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

const char help_mkfifo[] = "    Create named pipes (FIFOs).\n"
                           "\n"
                           "    -m mode         set the FIFO's mode (octal, or symbolic relative to\n"
                           "                    a=rw), not affected by umask\n"
                           "    file            FIFO (or FIFOs) to create\n"
                           "\n"
                           "    long options: --mode=ARG -m\n";

int
builtin_mkfifo(int argc, char* argv[]) {
  int c, ret = 0;
  unsigned int mode = 0666;
  char *modespec = NULL, *f;

  while((c = shell_getopt_long(argc, argv, "m:", "mode:=m")) > 0) {
    switch(c) {
      case 'm': modespec = shell_optarg; break;
      default: return builtin_invopt(argv);
    }
  }

  if(!argv[shell_optind]) {
    builtin_errmsg(argv, "missing operand", NULL);
    return 1;
  }

  if(modespec) {
    unsigned int octal;

    if(*modespec && scan_8int(modespec, &octal) == str_len(modespec))
      mode = octal & 07777;
    else if(!chmod_symbolic(modespec, &mode, 0)) {
      builtin_errmsg(argv, modespec, "invalid mode");
      return 1;
    }
  }

  while((f = argv[shell_optind++])) {
#if WINDOWS_NATIVE || defined(__wasi__) || defined(__wasm__)
    builtin_errmsg(argv, f, "not supported on this system");
    ret = 1;
#else
    if(mkfifo(f, modespec ? 0600 : 0666) == -1 || (modespec && chmod(f, mode) == -1)) {
      builtin_error(argv, f);
      ret = 1;
    }
#endif
  }

  return ret;
}
#endif /* BUILTIN_MKFIFO */
