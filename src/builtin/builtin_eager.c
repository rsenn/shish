/* stralloc.h first: buffer.h declares buffer_tosa() only after it */
#include "../../lib/stralloc.h"
#include "../builtin.h"
#include "../filter.h"
#include "../fdtable.h"
#include "../../lib/str.h"

/* a read-only producer as a chain stage. It runs when the stage is opened, so
 * it sees the shell as it is before the last stage changes anything. */
struct eager_filter {
  struct filter_in in;
  stralloc out;
  int ret;
  unsigned done : 1;
};

static int
eager_setup(void* ctx) {
  struct eager_filter* p = ctx;
  char** argv = p->in.errargv;
  struct builtin_cmd* b;
  buffer out, *saved = fd_out->w;
  int argc;

  for(argc = 1; argv[argc]; argc++)
    ;

  /* open() may be rolled back and rerun, so only forms that cannot fail or change anything:
     set, alias, alias -p, pwd, pwd -L, pwd -P */
  if(argc > 2 || (argc == 2 && !(!str_diff(argv[0], "alias") && !str_diff(argv[1], "-p")) &&
                  !(!str_diff(argv[0], "pwd") && (!str_diff(argv[1], "-L") || !str_diff(argv[1], "-P")))))
    return -1;

  if(!(b = builtin_search(argv[0], B_DEFAULT)))
    b = builtin_search(argv[0], B_SPECIAL);

  buffer_tosa(&out, &p->out);
  fd_out->w = &out;
  p->ret = b->fn(argc, argv);
  fd_out->w = saved;
  return 0;
}

static int
eager_step(void* ctx, const char** unit, size_t* len) {
  struct eager_filter* p = ctx;

  if(p->done)
    return 0;

  p->done = 1;
  *unit = p->out.s;
  *len = p->out.len;
  return 1;
}

static int
eager_status(void* ctx) {
  return ((struct eager_filter*)ctx)->ret;
}

static void
eager_finish(void* ctx) {
  stralloc_free(&((struct eager_filter*)ctx)->out);
}

static const struct filter_ops eager_ops = {
    .size = sizeof(struct eager_filter),
    .setup = eager_setup,
    .step = eager_step,
    .status = eager_status,
    .finish = eager_finish,
};
const struct builtin_filter eager_filter = {&eager_ops};
