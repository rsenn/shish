#include "../filter.h"
#include "../../lib/buffer.h"
#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/shell.h"
#include "../../lib/str.h"

/* ---- generic open/status/close/run behind a declarative filter_ops ---- */

int
filter_init(const struct filter_ops* ops, void* ctx, int argc, char* argv[], buffer* upstream) {
  struct filter_in* in = ctx;
  const char *err_arg, *err_msg;
  int ch;

  byte_zero(ctx, ops->size);

  if(ops->prepare && ops->prepare(ctx, &argc, &argv) < 0)
    return -1;

  if(ops->opts || ops->option) {
    int p, nv = 0, *idx = ops->permute ? alloc((size_t)argc * sizeof(int)) : NULL;

    for(;;) {
      ch = shell_getopt_long(argc, argv, ops->opts ? ops->opts : "", ops->longopts);

      if(ch > 0) {
        if(ch == SHELL_OPT_HELP || ch == SHELL_OPT_VERSION) {
          alloc_free(idx);
          return FILTER_HELP;
        }

        /* nseen: how many operands were set aside before this option */
        in->nseen = nv;

        if(!ops->option || ops->option(ctx, ch) < 0) {
          alloc_free(idx);
          return -1;
        }

        continue;
      }

      /* an operand stopped getopt: set it aside, keep scanning for options */
      p = shell_optind ? shell_optind : 1;

      if(idx && p < argc && argv[p] && (argv[p][0] != '-' || !argv[p][1]) && !(p > 1 && !str_diff(argv[p - 1], "--"))) {
        idx[nv++] = p;
        shell_optind++;
        continue;
      }

      break;
    }

    /* argv becomes [argv0 options... operands... rest], operands start at shell_optind */
    if(nv) {
      char** t = alloc((size_t)argc * sizeof(char*));

      if(t) {
        int i, j, k = 0;

        for(i = 1, j = 0; i < shell_optind; i++)
          if(j < nv && idx[j] == i)
            j++;
          else
            t[k++] = argv[i];

        for(j = 0; j < nv; j++)
          t[k++] = argv[idx[j]];

        for(i = 0; i < k; i++)
          argv[1 + i] = t[i];

        shell_optind -= nv;
        alloc_free(t);
      }
    }

    alloc_free(idx);
  }

  /* an option() error message survives filter_in_init()'s zeroing */
  err_arg = in->err_arg;
  err_msg = in->err_msg;
  filter_in_init(in, argv, argv[shell_optind] ? argv + shell_optind : NULL, upstream);
  in->err_arg = err_arg;
  in->err_msg = err_msg;
  return err_msg ? -1 : ops->setup ? ops->setup(ctx) : 0;
}
