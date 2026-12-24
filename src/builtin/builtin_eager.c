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

  /* "set -e", "set a b", "alias x=y" change the shell: decline, they get a fork */
  for(argc = 1; argv[argc]; argc++)
    if(argv[argc][str_chr(argv[argc], '=')] || !str_diff(argv[0], "set"))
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
