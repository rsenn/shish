#ifndef BUILTIN_H
#define BUILTIN_H

#include "filter.h"
#include "../lib/stralloc.h"

typedef enum { B_DEFAULT = 0x00, B_SPECIAL = 0x01, B_EXEC = 0x02 } builtin_flag;

typedef int(builtin_func)(int argc, char* argv[]);

struct builtin_cmd {
  const char* name;
  builtin_func* fn;
  builtin_flag flags;
  const char* args;
  const char* help;
  const struct builtin_filter* filter; /* NULL: not filter-capable (the common case) */
};

extern struct builtin_cmd builtin_table[];

struct builtin_cmd* builtin_search(const char* name, builtin_flag flags);

int builtin_errmsgn_nonl(char* argv[], const char* s, unsigned int n, char* msg);
int builtin_errmsgn(char* argv[], const char* s, unsigned int n, char* msg);
int builtin_errmsg_nonl(char* argv[], char* s, char* msg);
int builtin_errmsg(char* argv[], char* s, char* msg);
int builtin_error(char* argv[], char* s);
int builtin_invopt(char* argv[]);
void builtin_usage(const struct builtin_cmd* b, buffer* out);

/* builtin prototypes
 * ----------------------------------------------------------------------- */
int builtin_source(int argc, char* argv[]);
int builtin_true(int argc, char* argv[]);
int builtin_alias(int argc, char* argv[]);
int builtin_unalias(int argc, char* argv[]);
int builtin_awk(int argc, char* argv[]);
int builtin_basename(int argc, char* argv[]);
int builtin_bg(int argc, char* argv[]);
int builtin_break(int argc, char* argv[]);
int builtin_cat(int argc, char* argv[]);
int builtin_cd(int argc, char* argv[]);
int builtin_dirs(int argc, char* argv[]); /* dirs, popd, pushd: src/builtin/extra/builtin_dirstack.c */
int builtin_popd(int argc, char* argv[]);
int builtin_pushd(int argc, char* argv[]);
int builtin_chmod(int argc, char* argv[]);
int builtin_chown(int argc, char* argv[]);
int id_name(const char* file, unsigned long id, stralloc* out); /* src/builtin/core/id_name.c */
int builtin_stat(int argc, char* argv[]);
int builtin_seq(int argc, char* argv[]);
int builtin_ps(int argc, char* argv[]);
int builtin_chgrp(int argc, char* argv[]);
int builtin_command(int argc, char* argv[]);
int chmod_symbolic(const char* spec, unsigned int* mode, int is_dir);      /* src/builtin/core/builtin_chmod.c */
int builtin_rm_tree(char* argv[], stralloc* path, int force, int verbose); /* src/builtin/core/builtin_rm.c */
int builtin_digest(int argc, char* argv[]);
int builtin_cpmv(int argc, char* argv[]); /* cp and mv: src/builtin/core/builtin_cp.c */
int builtin_date(int argc, char* argv[]);
int builtin_dirname(int argc, char* argv[]);
int builtin_sort(int argc, char* argv[]);
int builtin_split(int argc, char* argv[]);
int builtin_tail(int argc, char* argv[]);
int builtin_env(int argc, char* argv[]);
int builtin_id(int argc, char* argv[]);
int builtin_dump(int argc, char* argv[]);
int builtin_echo(int argc, char* argv[]);
int builtin_eval(int argc, char* argv[]);
int builtin_exec(int argc, char* argv[]);
int builtin_exit(int argc, char* argv[]);
int builtin_export(int argc, char* argv[]);
int builtin_expr(int argc, char* argv[]);
int builtin_false(int argc, char* argv[]);
int builtin_fdtable(int argc, char* argv[]);
int builtin_fg(int argc, char* argv[]);
int builtin_fc(int argc, char* argv[]);
int builtin_find(int argc, char* argv[]);
int builtin_getopts(int argc, char* argv[]);
int builtin_grep(int argc, char* argv[]);
int builtin_hash(int argc, char* argv[]);
int builtin_help(int argc, char* argv[]);
int builtin_history(int argc, char* argv[]);
int builtin_fetch(int argc, char* argv[]);
int builtin_hostname(int argc, char* argv[]);
int builtin_jobs(int argc, char* argv[]);
int builtin_kill(int argc, char* argv[]);
int builtin_mkdir(int argc, char* argv[]);
int builtin_mkfifo(int argc, char* argv[]);
int builtin_mktemp(int argc, char* argv[]);
int builtin_link(int argc, char* argv[]);
int builtin_unlink(int argc, char* argv[]);
int builtin_local(int argc, char* argv[]);
int builtin_ln(int argc, char* argv[]);
int builtin_ls(int argc, char* argv[]);
int builtin_printf(int argc, char* argv[]);
int builtin_pwd(int argc, char* argv[]);
int builtin_read(int argc, char* argv[]);
int builtin_readlink(int argc, char* argv[]);
int builtin_readonly(int argc, char* argv[]);
int builtin_realpath(int argc, char* argv[]);
int builtin_return(int argc, char* argv[]);
int builtin_rm(int argc, char* argv[]);
int builtin_rmdir(int argc, char* argv[]);
int builtin_sed(int argc, char* argv[]);
int builtin_set(int argc, char* argv[]);
int builtin_shift(int argc, char* argv[]);
int builtin_sleep(int argc, char* argv[]);
int builtin_head(int argc, char* argv[]);
int builtin_uniq(int argc, char* argv[]);
int builtin_cut(int argc, char* argv[]);
int builtin_nl(int argc, char* argv[]);
int builtin_tr(int argc, char* argv[]);
int builtin_paste(int argc, char* argv[]);
int builtin_tee(int argc, char* argv[]);
int builtin_test(int argc, char* argv[]);
int builtin_times(int argc, char* argv[]);
int builtin_timeout(int argc, char* argv[]);
int builtin_touch(int argc, char* argv[]);
int builtin_trap(int argc, char* argv[]);
int builtin_type(int argc, char* argv[]);
int builtin_ulimit(int argc, char* argv[]);
int builtin_umask(int argc, char* argv[]);
int builtin_unset(int argc, char* argv[]);
int builtin_uname(int argc, char* argv[]);
int builtin_wait(int argc, char* argv[]);
int builtin_wc(int argc, char* argv[]);
int builtin_pgrep(int argc, char* argv[]);
int builtin_pkill(int argc, char* argv[]);
int builtin_uptime(int argc, char* argv[]);
int builtin_vmstat(int argc, char* argv[]);
int builtin_skill(int argc, char* argv[]);
int builtin_snice(int argc, char* argv[]);
int builtin_free(int argc, char* argv[]);
int builtin_which(int argc, char* argv[]);
int builtin_xargs(int argc, char* argv[]);
int builtin_uncompress(int argc, char* argv[]);
int builtin_uncompress_to(int argc, char* argv[], buffer* out);
int builtin_compress(int argc, char* argv[]);
int builtin_tar(int argc, char* argv[]); /* src/builtin/extra/builtin_tar.c */
void archive_sigchld_hold(int on);       /* src/builtin/filter/builtin_uncompress.c */

/* filters: the stream-processing form of a builtin, chained in pipelines without a fork
 * ----------------------------------------------------------------------- */
extern const struct builtin_filter compress_filter;   /* src/builtin/filter/builtin_compress.c */
extern const struct builtin_filter uncompress_filter; /* src/builtin/filter/builtin_uncompress.c */
extern const struct builtin_filter eager_filter;  /* src/builtin/builtin_eager.c */
extern const struct builtin_filter printf_filter;     /* src/builtin/core/builtin_printf.c */
extern const struct builtin_filter echo_filter;       /* src/builtin/core/builtin_echo.c */
extern const struct builtin_filter cat_filter;        /* src/builtin/filter/builtin_cat.c */
extern const struct builtin_filter sort_filter;       /* src/builtin/filter/builtin_sort.c */
extern const struct builtin_filter tail_filter;       /* src/builtin/filter/builtin_tail.c */
extern const struct builtin_filter grep_filter;       /* src/builtin/filter/builtin_grep.c */
extern const struct builtin_filter sed_filter;        /* src/builtin/filter/builtin_sed.c */
extern const struct builtin_filter head_filter;       /* src/builtin/filter/builtin_head.c */
extern const struct builtin_filter uniq_filter;       /* src/builtin/filter/builtin_uniq.c */
extern const struct builtin_filter nl_filter;         /* src/builtin/filter/builtin_nl.c */
extern const struct builtin_filter tr_filter;         /* src/builtin/filter/builtin_tr.c */
extern const struct builtin_filter paste_filter;      /* src/builtin/filter/builtin_paste.c */
extern const struct builtin_filter cut_filter;        /* src/builtin/filter/builtin_cut.c */
extern const struct builtin_filter filter_tar;        /* src/builtin/extra/builtin_tar.c */

/* builtin help text, one string per builtin_<name>() implementation
 * (shared between every table entry that dispatches to the same
 * function, e.g. "." and "source")
 * ----------------------------------------------------------------------- */
extern const char help_alias[];
extern const char help_unalias[];
extern const char help_awk[];
extern const char help_basename[];
extern const char help_break[];
extern const char help_cat[];
extern const char help_cd[];
extern const char help_chmod[];
extern const char help_command[];
extern const char help_cp[];
extern const char help_date[];
extern const char help_digest[];
extern const char help_sort[];
extern const char help_split[];
extern const char help_tail[];
extern const char help_env[];
extern const char help_id[];
extern const char help_mv[];
extern const char help_dirs[];
extern const char help_popd[];
extern const char help_pushd[];
extern const char help_dirname[];
extern const char help_dump[];
extern const char help_echo[];
extern const char help_eval[];
extern const char help_exec[];
extern const char help_exit[];
extern const char help_export[];
extern const char help_expr[];
extern const char help_false[];
extern const char help_fdtable[];
extern const char help_fg[];
extern const char help_fc[];
extern const char help_find[];
extern const char help_bg[];
extern const char help_getopts[];
extern const char help_grep[];
extern const char help_hash[];
extern const char help_help[];
extern const char help_history[];
extern const char help_fetch[];
extern const char help_hostname[];
extern const char help_jobs[];
extern const char help_kill[];
extern const char help_link[];
extern const char help_unlink[];
extern const char help_ln[];
extern const char help_local[];
extern const char help_ls[];
extern const char help_mkdir[];
extern const char help_mkfifo[];
extern const char help_mktemp[];
extern const char help_printf[];
extern const char help_pwd[];
extern const char help_read[];
extern const char help_readlink[];
extern const char help_readonly[];
extern const char help_realpath[];
extern const char help_return[];
extern const char help_rm[];
extern const char help_rmdir[];
extern const char help_sed[];
extern const char help_set[];
extern const char help_shift[];
extern const char help_sleep[];
extern const char help_source[];
extern const char help_head[];
extern const char help_uniq[];
extern const char help_cut[];
extern const char help_nl[];
extern const char help_tr[];
extern const char help_paste[];
extern const char help_tee[];
extern const char help_test[];
extern const char help_times[];
extern const char help_timeout[];
extern const char help_touch[];
extern const char help_trap[];
extern const char help_true[];
extern const char help_type[];
extern const char help_ulimit[];
extern const char help_umask[];
extern const char help_unset[];
extern const char help_uname[];
extern const char help_wait[];
extern const char help_wc[];
extern const char help_pgrep[];
extern const char help_pkill[];
extern const char help_chown[];
extern const char help_stat[];
extern const char help_seq[];
extern const char help_ps[];
extern const char help_chgrp[];
extern const char help_uptime[];
extern const char help_vmstat[];
extern const char help_skill[];
extern const char help_snice[];
extern const char help_free[];
extern const char help_which[];
extern const char help_xargs[];
extern const char help_compress[];
extern const char help_uncompress[];
extern const char help_tar[];

#else
#warning "builtin.h included twice"
#endif /* BUILTIN_H */
