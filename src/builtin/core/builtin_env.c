#include "builtin_config.h"

#if BUILTIN_ENV

#include "../../builtin.h"
#include "../../exec.h"
#include "../../fdtable.h"
#include "../../var.h"
#include "../../vartab.h"
#include "../../../lib/shell.h"
#include "../../../lib/stralloc.h"
#include "../../../lib/alloc.h"
#include "../../../lib/str.h"
#include "../../../lib/byte.h"
#include "../../../lib/sig.h"
#include <errno.h>

const char help_env[] = "    Run a utility in a changed environment, or print the environment.\n"
                        "\n"
                        "    -i              start with an empty environment\n"
                        "    -u name         remove name from the environment\n"
                        "    --default-signal[=SIG[,SIG...]]\n"
                        "                    reset SIG (default: all) to its default action for utility\n"
                        "    name=value      set name in the environment\n"
                        "    utility         command to run (functions are not considered)\n"
                        "    argument        argument for utility\n"
                        "\n"
                        "    Without utility the resulting environment is printed.\n"
                        "\n"
                        "    long options: --ignore-environment -i, --unset=ARG -u\n";

/* hide a variable for the utility: a local, unexported, unset shadow
 * ----------------------------------------------------------------------- */
static void
env_hide(const char* name) {
  struct var* v = var_create(name, V_LOCAL);

  if(v)
    v->flags = (v->flags & ~V_EXPORT) | V_UNSET;
}

int
builtin_env(int argc, char* argv[]) {
  int c, clear = 0, ret = 0, i;
  struct vartab vars;
  struct command cmd;
  stralloc names, sa;
  size_t n;
  char** envp;
  struct sigaction old[SHISH_NSIG];
  char dfl[SHISH_NSIG] = {0}, anydfl = 0;

  stralloc_init(&names);

  while((c = shell_getopt_long(argc, argv, "iu:", "ignore-environment=i unset:=u default-signal?=d")) > 0) {
    switch(c) {
      case 'i': clear = 1; break;
      case 'u':
        stralloc_cats(&names, shell_optarg);
        stralloc_catc(&names, '\0');
        break;
      case 'd': {
        const char* a = shell_optarg;

        anydfl = 1;

        if(!a || !*a) {
          for(i = 1; i < SHISH_NSIG; i++)
            dfl[i] = i != SIGKILL && i != SIGSTOP && i != SIGCHLD;
          break;
        }

        while(*a) {
          size_t l = str_chr(a, ',');
          char nm[32];
          int sg;

          if(l >= sizeof(nm))
            l = sizeof(nm) - 1;

          byte_copy(nm, l, a);
          nm[l] = '\0';

          if((sg = sig_byname(nm)) < 0 || sg >= SHISH_NSIG) {
            builtin_errmsg(argv, nm, "invalid signal");
            ret = 125;
            goto done;
          }

          dfl[sg] = 1;
          a += l;
          a += *a == ',';
        }

        break;
      }
      default: ret = builtin_invopt(argv) ? 125 : 0; goto done;
    }
  }

  vartab_push(&vars, 1);

  /* -i: shadow everything that is exported */
  if(clear) {
    n = var_count(V_EXPORT);
    envp = var_export(alloc((n + 1) * sizeof(char*)));

    for(i = 0; envp[i]; i++) {
      stralloc name;

      stralloc_init(&name);
      stralloc_catb(&name, envp[i], str_chr(envp[i], '='));
      stralloc_nul(&name);
      env_hide(name.s);
      stralloc_free(&name);
    }

    alloc_free(envp);
  }

  for(i = 0; (size_t)i < names.len; i += str_len(names.s + i) + 1)
    env_hide(names.s + i);

  /* name=value operands */
  while(argv[shell_optind] && str_chr(argv[shell_optind], '=') < str_len(argv[shell_optind])) {
    stralloc_init(&sa);
    stralloc_copys(&sa, argv[shell_optind]);
    stralloc_nul(&sa);

    if(str_chr(sa.s, '=') == 0 || !var_setsa(&sa, V_EXPORT | V_LOCAL)) {
      builtin_errmsg(argv, argv[shell_optind], "invalid assignment");
      stralloc_free(&sa);
      ret = 125;
      vartab_pop(&vars);
      goto done;
    }

    stralloc_free(&sa);
    shell_optind++;
  }

  if(!argv[shell_optind]) {
    n = var_count(V_EXPORT);
    envp = var_export(alloc((n + 1) * sizeof(char*)));

    for(i = 0; envp[i]; i++) {
      buffer_puts(fd_out->w, envp[i]);
      buffer_putc(fd_out->w, '\n');
    }

    buffer_flush(fd_out->w);
    alloc_free(envp);
    vartab_pop(&vars);
    goto done;
  }

  if(anydfl)
    for(i = 1; i < SHISH_NSIG; i++)
      if(dfl[i]) {
        struct sigaction d = {0};

        d.sa_handler = SIG_DFL;

        if(sig_action(i, &d, &old[i]) < 0)
          dfl[i] = 0;
      }

  /* env runs programs: a function of the same name is not a candidate */
  cmd = exec_hash(argv[shell_optind], H_FUNCTION);

  if(cmd.ptr) {
    ret = exec_command(&cmd, argc - shell_optind, &argv[shell_optind], 0);
  } else {
    errno = exec_lasterrno ? exec_lasterrno : ENOENT;
    ret = exec_error();
    errno = exec_lasterrno ? exec_lasterrno : ENOENT;
    builtin_error(argv, argv[shell_optind]);
  }

  for(i = 1; anydfl && i < SHISH_NSIG; i++)
    if(dfl[i])
      sig_action(i, &old[i], NULL);

  vartab_pop(&vars);

done:
  stralloc_free(&names);
  return ret;
}
#endif /* BUILTIN_ENV */
