#include "builtin_config.h"

#if BUILTIN_ECHO

#include "../../../lib/stralloc.h"
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../sh.h"
#include "../../../lib/scan.h"
#include "../../../lib/str.h"
#include "../../../lib/alloc.h"

/* output stuff
 * ----------------------------------------------------------------------- */
const char help_echo[] =
    "    Write arguments to standard output.\n"
    "\n"
    "    -n              suppress the trailing newline\n"
    "    -e              enable \\n \\t \\r \\v \\b \\f \\\\ \\0NNN \\xHH escapes\n"
    "    -E              disable those escapes (default)\n"
    "    arg             text to print, space-separated\n"
    "\n"
    "    A leading '-' operand not made up entirely of n/e/E letters\n"
    "    ends option parsing and is itself printed.\n";

/* write the arguments to out; the trailing newline is part of it unless -n
 * ----------------------------------------------------------------------- */
static void
echo_write(buffer* out, int argc, char* argv[]) {
  int i, nonl = 0, eval = 0, stop = 0, optind = 1;

  /* echo doesn't have real options in the getopt sense: any word
     starting with "-" that isn't made up entirely of n/e/E letters
     ends option parsing and is itself the first operand, printed
     as-is -- there's no such thing as an "invalid option" to echo. */
  for(; optind < argc; optind++) {
    const char* arg = argv[optind];
    size_t j;

    if(arg[0] != '-' || arg[1] == '\0')
      break;

    for(j = 1; arg[j]; j++)
      if(arg[j] != 'n' && arg[j] != 'e' && arg[j] != 'E')
        break;

    if(arg[j])
      break;

    for(j = 1; arg[j]; j++) {
      switch(arg[j]) {
        case 'n': nonl = 1; break;
        case 'e': eval = 1; break;
        case 'E': eval = 0; break;
      }
    }
  }

  for(i = optind; i < argc && !stop; i++) {
    const char* arg = argv[i];
    size_t len = str_len(arg);
    char* s = eval ? alloc(len) : str_dup(arg);

    if(eval)
      len = scan_unescape(arg, len, s, &stop);

    buffer_put(out, s, len);

    alloc_free(s);

    if(i + 1 < argc && !stop)
      buffer_putspace(out);
  }

  if(!nonl && !stop)
    buffer_putc(out, '\n');
}

int
builtin_echo(int argc, char* argv[]) {
  echo_write(fd_out->w, argc, argv);
  buffer_flush(fd_out->w);
  return 0;
}

/* echo as a chained producer: its whole output is one unit, formatted on the first step()
 * ----------------------------------------------------------------------- */
struct echo {
  struct filter_in in;
  stralloc out;
  int argc;
  unsigned done : 1;
};

static int
echo_setup(void* ctx) {
  struct echo* e = ctx;

  while(e->in.errargv[e->argc])
    e->argc++;

  return 0;
}

static int
echo_step(void* ctx, const char** unit, size_t* len) {
  struct echo* e = ctx;
  buffer b;

  if(e->done)
    return 0;

  e->done = 1;
  buffer_tosa(&b, &e->out);
  echo_write(&b, e->argc, e->in.errargv);
  buffer_flush(&b);
  *unit = e->out.s;
  *len = e->out.len;
  return 1;
}

static void
echo_finish(void* ctx) {
  stralloc_free(&((struct echo*)ctx)->out);
}

const struct filter_ops echo_ops = {
    .size = sizeof(struct echo),
    .setup = echo_setup,
    .step = echo_step,
    .finish = echo_finish,
};
const struct builtin_filter echo_filter = {&echo_ops};
#endif /* BUILTIN_ECHO */
