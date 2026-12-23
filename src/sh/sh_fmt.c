#ifdef HAVE_CONFIG_H
#include "config.h"
#include "../trace.h"
#endif

#ifdef SHFORMAT

#ifdef HAVE_ALLOCA_H
#include <alloca.h>
#endif
#include "../fd.h"
#include "../fdtable.h"
#include "../sh.h"
#include "../source.h"
#include "../parse.h"
#include "../../lib/path.h"
#include "../../lib/str.h"
#include "../../lib/uint32.h"
#include "../../lib/scan.h"
#include "../../lib/open.h"
#include "../../lib/buffer.h"

#ifdef BINARY_AST
#include "../tree_ser.h"
#include "../../lib/arena.h"
#endif
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>

extern const char* tree_separator;
extern unsigned int tree_columnwrap;

/* usage text, scoped to the options this tool actually accepts --
 * shformat never executes anything, so it has no use for shish's
 * xtrace/errexit/job-control/etc. interpreter flags.
 * ----------------------------------------------------------------------- */
static void
fmt_usage(void) {
  buffer_puts(fd_err->w, "usage: ");
  buffer_puts(fd_err->w, sh_name);
  buffer_puts(fd_err->w,
              " [-c command_string] [-i] [-w NUM] [-l COLS] [script]\n"
              "\n"
              "    -c command_string   format command_string instead of a script/stdin\n"
#ifdef BINARY_AST
              "                        (a binary AST, see shparse -S, is read as such)\n"
#endif
              "    -i                  rewrite the input file in place\n"
              "    -w NUM              indent width, in spaces (default 2)\n"
              "    -l COLS             wrap long lines at COLS columns\n");
  buffer_flush(fd_err->w);
}

int sh_argc;
char** sh_argv;
const char* sh_name;
unsigned int indent_width = 2;
char* tmpl = 0;
int inplace = 0;

const char* in_file = 0;
stralloc out_file;
int out_fd = 1;
buffer out_buf;

int sh_no_position = 0;
int sh_interactive = 0;

/* main routine
 * ----------------------------------------------------------------------- */
int
main(int argc, char** argv, char** envp) {
  unsigned int i;
  int c, e, v;
  struct fd* fd;
  struct source src;
  char* cmds = NULL;
  struct parser p;
  stralloc cmd;
  enum tok_flag tok;
  stralloc separator;
  stralloc_init(&separator);
  stralloc_init(&out_file);

  fd_expected = STDERR_FILENO + 1;

  /* create new fds for every valid file descriptor until stderr */
  for(e = STDIN_FILENO; e <= STDERR_FILENO; e++) {
    int flags;

    if((flags = fdtable_check(e))) {
      fd = fd_push_allocb(e, flags);
      fd_setfd(fd, e);
    } else {
      if(e < fd_expected)
        fd_expected = e;
    }
  }

  /* stat the file descriptors and then set the buffers */
  fdtable_foreach(v) {
    fd_stat(fdtable[v]);
    fd_setbuf(fdtable[v], &fdtable[v][1], FD_BUFSIZE);
  }

  /* set initial $0 */
  sh_argv0 = argv[0];
  sh_name = path_basename_s(sh_argv0);

  shell_init(buffer_2, sh_name);

  /* parse command line arguments */
  while((c = shell_getopt(argc, argv, "c:iw:l:")) > 0)
    switch(c) {
      case 'c': cmds = shell_optarg; break;
      case 'i': inplace = 1; break;
      case 'w': scan_uint(shell_optarg, &indent_width); break;
      case 'l': scan_uint(shell_optarg, &tree_columnwrap); break;
      default: fmt_usage(); return 1;
    }

  TRACE(TRACE_SH, "fmt.config", trace_int("columnwrap", tree_columnwrap), trace_int("indent_width", indent_width));

  for(i = 0; i < indent_width; i++)
    stralloc_catc(&separator, ' ');
  stralloc_nul(&separator);
  tree_separator = separator.s;

  /* set up the source fd (where the shell reads from) */
  fd = fd_push_alloc(STDSRC_FILENO, FD_READ);

  if(cmds)
    fd_string(fd_src, cmds, str_len(cmds));

  else if(argv[shell_optind]) {
    in_file = argv[shell_optind];
    fd_mmap(fd_src, argv[shell_optind]);

    sh_argv0 = argv[shell_optind++];

    if(inplace)
      out_fd = open_temp(&tmpl);
  }

  else if(fd_in)
    fd_dup(fd_src, STDIN_FILENO);

  if(fd_needbuf(fd_src))
    fd_setbuf(fd_src, &fd_src[1], FD_BUFSIZE);

  /* set our basename for the \v prompt escape seq and maybe other stuff*/
  sh_name = path_basename_s(sh_argv0);

  if(*sh_name == '-')
    sh_name++;

  /* set global shell argument vector */
  sh_argv = &argv[shell_optind];
  sh_argc = argc - shell_optind;

  source_push(&src);

  stralloc_init(&cmd);

  parse_init(&p, P_COMMENT);

  buffer_init(&out_buf, &buffer_op_write, out_fd, alloca(1024), 1024);

#ifdef BINARY_AST
  /* a binary AST has no text to parse: print its tree */
  if(tree_sniff(source->b)) {
    arena ar;
    union node* tree;
    int err = 0;

    arena_init(&ar, &arena_heap, 0);
    tree = tree_load(&ar, source->b, &err);

    if(err) {
      buffer_puts(fd_err->w, "shformat: not a valid binary AST\n");
      buffer_flush(fd_err->w);
      return 1;
    }

    if(tree) {
      tree_catlist(tree, &cmd, "\n");
      buffer_putsa(&out_buf, &cmd);
      buffer_putnlflush(&out_buf);
    }
  } else
#endif
  while(!(((tok = parse_gettok(&p, P_DEFAULT)) & T_EOF))) {
    union node* list;
    stralloc* sa = tok == -2 ? &p.sa : &cmd;

    if(tok >= 0) {
      p.pushback++;
      parse_lineno = source->position.line;

      /* launch the parser to get a complete command */
      list = parse_list(&p);
      stralloc_zero(&cmd);

      if(list)
        tree_cat(list, &cmd);

      if(!(p.tok & (T_NL | T_SEMI | T_BGND)) && p.tok != T_EOF) {
        /* a genuine syntax error -- a clean T_EOF right after the
           last command (no trailing separator) is not one, and
           falls through to be formatted like any other line. */
        parse_error(&p, 0);

        /* exit if not interactive */
        if(!sh_interactive)
          exit(1);

        /* ..otherwise discard the input buffer */
        source_flush();
        p.pushback = 0;
      }

      if(p.tok & (T_NL | T_SEMI | T_BGND))
        p.pushback = 0;
    }

    buffer_putsa(&out_buf, sa);
    buffer_putnlflush(&out_buf);
  }

  if(inplace) {
    stralloc_copys(&out_file, in_file);
    stralloc_cats(&out_file, "~");
    stralloc_nul(&out_file);

    unlink(out_file.s);

    if(rename(in_file, out_file.s) != -1)
      rename(tmpl, in_file);
  }

  return 0;
}
#endif