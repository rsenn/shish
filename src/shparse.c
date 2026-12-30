#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef SHPARSE

#ifdef HAVE_ALLOCA_H
#include <alloca.h>
#endif
#include "fd.h"
#include "fdtable.h"
#include "sh.h"
#include "source.h"
#include "parse.h"
#include "ast.h"
#include "../lib/stralloc.h"
#ifdef BINARY_AST
#include "tree_ser.h"
#include "../lib/arena.h"
#endif
#include "../lib/alloc.h"
#include "../lib/byte.h"
#include "../lib/path.h"
#include "../lib/str.h"
#include "../lib/uint32.h"
#include "../lib/scan.h"
#include "../lib/open.h"
#include "../lib/buffer.h"

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>

extern const char* tree_separator;
extern unsigned int tree_columnwrap;

/* usage text, scoped to the options this tool actually accepts --
 * shparse never executes anything, so it has no use for shish's
 * xtrace/errexit/job-control/etc. interpreter flags.
 *
 * three modes, by what is read and what is written:
 *   (default)  script text -> JSON
 *   -S         script text -> binary AST (tree_serialize)   only with BINARY_AST
 *   -D         binary AST  -> JSON       (tree_deserialize) only with BINARY_AST
 * ----------------------------------------------------------------------- */
static void
ast_usage(buffer* out) {
  buffer_puts(out, "usage: ");
  buffer_puts(out, sh_name);
  buffer_puts(out,
#ifdef BINARY_AST
              " [-S | -I | -T | -D]"
#endif
              " [-c command_string] [-C] [-P] [-o FILE] [-w NUM|STR] [-l COLS] [-r MODE] [-nm5bsx] [script]\n"
              "\n"
#ifdef BINARY_AST
              "    -S                  save: write the binary AST instead of JSON\n"
              "    -I                  like -S, with the strings inline, no atom table\n"
              "    -T                  like -S, as a stream: one blob per command, run as it arrives\n"
              "    -D                  read a binary AST (file or stdin), write JSON\n"
#endif
              "    -c command_string   parse command_string instead of a script/stdin\n"
              "    -C                  keep the comments (in the JSON, and with -S)\n"
              "    -P                  suppress position information (with -S: not stored)\n"
              "    -o FILE             write output to FILE instead of stdout\n"
              "    -w NUM|STR          indent: a number of spaces (default 2), or the string itself\n"
              "    -l COLS             keep an object or array on one line if it ends by column COLS\n"
              "    -r MODE             position field(s): loc, range, or both (default loc)\n"
              "    -n                  NDJSON: one single-line JSON object per top-level command\n"
              "    -m                  minify: no whitespace at all (overrides -w and -l)\n"
              "    -5                  JSON5 output: same as -b -s -x\n"
              "    -b                  keys without quotes\n"
              "    -s                  strings in single quotes\n"
              "    -x                  numbers in hexadecimal\n"
              "    --help              show this text (anywhere before \"--\")\n"
              "\n"
              "  Script to JSON also accepts <<<word (redirect flag 0x200), <(list) and\n"
              "  >(list) (command_substitution flags 0x200000, 0x400000), and\n"
              "  \"function name [()] body\" (a function like any other).\n");
  buffer_flush(out);
}

int sh_argc;
char** sh_argv;
const char* sh_name;
unsigned int indent_width = 2;
const char* tmpl = 0;

const char* in_file = 0;
stralloc out_file;

int  sh_interactive = 0;
#if PARSE_EXTENDED
int parse_extended;
#endif

/* -C: the comments, placed into the command lists as the parser finishes them */
static struct tree_comments comments;

/* the block of comment lines still growing, and where its last line ends */
static stralloc block;
static struct location block_at;
static size_t block_line, block_end;

/* appends the block to the comments */
static void
flush_comment(void) {
  char* text;

  if(!block.len)
    return;

  if((text = str_ndup(block.s, block.len)))
    tree_comment_add(&comments, &block_at, text, block.len);

  stralloc_zero(&block);
}

/* where each command of the lists being parsed starts */
static struct item {
  const union node* node;
  size_t offset;
}* items;

static size_t nitems, aitems;

static size_t
list_begin(void) {
  flush_comment();
  return comments.n;
}

static void
list_item(const union node* node, size_t offset) {
  struct item* v;

  if(nitems == aitems) {
    if(!(v = alloc_re(items, (aitems ? aitems * 2 : 64) * sizeof(*v))))
      return;

    items = v;
    aitems = aitems ? aitems * 2 : 64;
  }

  items[nitems].node = node;
  items[nitems++].offset = offset;
}

/* the comments since mark that no inner list took go after the last command
 * starting before them */
static void
list_end(const union node* list, size_t mark) {
  size_t i, k, index;
  const union node* node;

  flush_comment();

  for(i = mark; i < comments.n; i++) {
    struct tree_comment* c = &comments.v[i];

    if(c->placed)
      continue;

    for(node = list, index = 0; node; node = node->next, index++) {
      for(k = nitems; k && items[k - 1].node != node; k--) {}

      /* a later part of a "a; b" line has no start of its own */
      if(k && items[k - 1].offset > c->loc.offset)
        break;
    }

    c->list = list;
    c->index = index;
    c->placed = 1;
  }
}

/* parse_comment_hook: comments on successive lines, in the same column and with
 * only blanks between them, are one entry, indentation included. A "#!" line at
 * the start of the script stays on its own */
static void
keep_comment(const struct location* loc, const char* s, size_t len) {
  struct location at = *loc;

  while(len) {
    int shebang;
    size_t line = byte_chr(s, len, '\n'), n = line, i;

    while(n && (s[n - 1] == '\r' || s[n - 1] == '\n'))
      n--;

    shebang = block.len > 1 && block_at.line == 1 && block_at.column == 1 && !byte_diff(block.s, 2, "#!");

    if(n) {
      if(block.len && !shebang && at.line == block_line + 1 && at.column == block_at.column && at.offset <= block_end + at.column + 1) {
        stralloc_catc(&block, '\n');

        for(i = 1; i < at.column; i++)
          stralloc_catc(&block, ' ');
      } else {
        flush_comment();
        block_at = at;
      }

      stralloc_catb(&block, s, n);
      block_line = at.line;
      block_end = at.offset + n;
    }

    if(line == len)
      break;

    at.line++;
    at.column = 1;
    at.offset += line + 1;
    s += line + 1;
    len -= line + 1;
  }
}

#ifdef BINARY_AST
/* read a whole binary AST from file (or stdin) and rebuild the tree in ar
 * ----------------------------------------------------------------------- */
static union node*
load_tree(arena* ar, const char* file) {
  stralloc blob;
  buffer b;
  char tmp[4096];
  ssize_t n;
  int fd = file ? open_file(file, O_RDONLY, 0) : STDIN_FILENO, err = 0;
  union node* root;
  const char* name;

  if(fd < 0) {
    buffer_puts(fd_err->w, "shparse: cannot open ");
    buffer_puts(fd_err->w, file);
    buffer_putc(fd_err->w, '\n');
    buffer_flush(fd_err->w);
    return 0;
  }

  stralloc_init(&blob);

  while((n = read(fd, tmp, sizeof(tmp))) > 0)
    stralloc_catb(&blob, tmp, n);

  buffer_frombuf(&b, blob.s, blob.len);
  root = tree_deserialize(ar, &b, &name, &comments, &err);

  if(err != TREE_SER_OK) {
    buffer_puts(fd_err->w, "shparse: not a valid binary AST\n");
    buffer_flush(fd_err->w);
    return 0;
  }

  /* positions print through the source fd's name */
  fd_src->name = name;
  return root;
}
#endif

/* options may follow the script name: move every option, with its value, in front
 * of the operands, in order, so that shell_getopt() sees them all
 *
 *   shparse -C f.sh -r both -n   ->   shparse -C -r both -n f.sh
 *
 * what comes after "--" stays an operand. The options with a value are
 * c, l, o, w and r, as in the shell_getopt() string of main().
 * ----------------------------------------------------------------------- */
static void
options_first(int argc, char** argv) {
  char** operands = alloca(argc * sizeof(*operands));
  int i, n = 0, o = 1;

  for(i = 1; i < argc && str_diff(argv[i], "--"); i++) {
    const char* p;

    if(argv[i][0] != '-' || !argv[i][1]) {
      operands[n++] = argv[i];
      continue;
    }

    argv[o++] = argv[i];

    for(p = argv[i] + 1; *p; p++)
      if("clowr"[str_chr("clowr", *p)]) {
        if(!p[1] && i + 1 < argc)
          argv[o++] = argv[++i];

        break;
      }
  }

  for(; i < argc; i++)
    operands[n++] = argv[i];

  for(i = 0; i < n; i++)
    argv[o++] = operands[i];
}

/* main routine
 * ----------------------------------------------------------------------- */
int
main(int argc, char** argv, char** envp) {
  unsigned int i;
  int c, e, v, indent = 2;
  int loc_mode = 1; /* position fields per node: 0 none, 1 loc, 2 range, 3 both */
  const char* tab = 0;
  unsigned int width = 0;
  int save = 0, load = 0, ndjson = 0, minify = 0, bare_keys = 0, single_quotes = 0, hex_numbers = 0;
#ifdef BINARY_AST
  int inline_strings = 0;
#endif
  struct fd* fd;
  struct source src;
  char* cmds = NULL;
  /*  struct var* envvars;*/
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

      /* diagnostics go to fd_err unchecked: give it the entry "2>&-" makes */
      if(e == STDERR_FILENO)
        fd_null(fd_push_allocb(e, FD_WRITE));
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

  /* wherever it is, and before any -o has touched its file */
  for(v = 1; v < argc && str_diff(argv[v], "--"); v++)
    if(fd_out && !str_diff(argv[v], "--help")) {
      ast_usage(fd_out->w);
      return 0;
    }

  options_first(argc, argv);

  /* parse command line arguments */
  while((c = shell_getopt(argc,
                          argv,
                          "c:Cl:o:w:Pr:nm5bsx"
#ifdef BINARY_AST
                          "SIDT"
#endif
                          )) > 0)
    switch(c) {
      case 'c': cmds = shell_optarg; break;
      case 'C':
        parse_comment_hook = keep_comment;
        parse_list_begin_hook = list_begin;
        parse_list_item_hook = list_item;
        parse_list_end_hook = list_end;
        break;
      case 'P': loc_mode = 0; break;
#ifdef BINARY_AST
      case 'S': save = 1; break;
      case 'D': load = 1; break;
      case 'I': save = 1, inline_strings = TREE_SER_INLINE; break;
      case 'T': save = 1, inline_strings = TREE_SER_STREAM; break;
#endif
      case 'o': {
        /* the file replaces stdout: same push + lazy open + move as a "> FILE" redirection */
        struct fd* o = fd_push_allocb(STDOUT_FILENO, FD_WRITE);

        fd_open(o, shell_optarg, 0);

        /* fdtable_open() reports the failure itself */
        if(fdtable_open(o, FDTABLE_MOVE) == FDTABLE_ERROR)
          return 1;

        fd_setbuf(o, &o[1], FD_BUFSIZE);
        break;
      }
      case 'w':
        /* all digits: that many spaces, anything else: the indent string */
        if(shell_optarg[scan_int(shell_optarg, &indent)])
          tab = shell_optarg;

        break;
      case 'l': scan_uint(shell_optarg, &width); break;
      case 'n': ndjson = 1; break;
      case 'm': minify = 1; break;
      case '5': bare_keys = single_quotes = hex_numbers = 1; break;
      case 'b': bare_keys = 1; break;
      case 's': single_quotes = 1; break;
      case 'x': hex_numbers = 1; break;
      case 'r':
        /* -r loc|range|both: which position field(s) to emit per node
         * (default: loc only). -P still overrides both to none. */
        if(loc_mode)
          loc_mode = (str_diff(shell_optarg, "range") != 0) | (str_diff(shell_optarg, "loc") != 0) << 1;

        break;
      default: ast_usage(fd_err->w); return 1;
    }

  /* stdout closed and no -o: there is nowhere to write */
  if(!fd_out) {
    if(fd_err) {
      buffer_puts(fd_err->w, "shparse: standard output is closed\n");
      buffer_flush(fd_err->w);
    }

    return 1;
  }

  if((save && load) || (load && cmds)) {
    ast_usage(fd_err->w);
    return 1;
  }

#if PARSE_EXTENDED
  /* a binary AST is for running and reprinting, which know no extensions */
  parse_extended = !save;
#endif

  for(i = 0; i < indent_width; i++)
    stralloc_catc(&separator, ' ');
  stralloc_nul(&separator);
  tree_separator = separator.s;

  {
    union node* script = 0;
#ifdef BINARY_AST
    arena ar;

    arena_init(&ar, &arena_heap, 0);

    if(load) {
      fd_push_alloc(STDSRC_FILENO, FD_READ);

      if(!(script = load_tree(&ar, argv[shell_optind])) && !comments.n)
        return 1;
    } else
#endif
    {
      /* set up the source fd (where the shell reads from) */
      fd = fd_push_alloc(STDSRC_FILENO, FD_READ);

      if(cmds)
        fd_string(fd_src, cmds, str_len(cmds));

      else if(argv[shell_optind]) {
        in_file = argv[shell_optind];
        fd_mmap(fd_src, argv[shell_optind]);

        sh_argv0 = argv[shell_optind++];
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
      script = parse_program();
    }

    /* the script is a list too */
    if(!load && parse_list_end_hook)
      parse_list_end_hook(script, 0);

#ifdef BINARY_AST
    if(save) {
      stralloc blob;
      buffer b = BUFFER_INIT_SA(&blob);
      int err = 0;

      stralloc_init(&blob);

      if(!tree_serialize(&b, script, (loc_mode ? 0 : TREE_SER_STRIP_LOC) | inline_strings, fd_src->name, &comments, &err) || err != TREE_SER_OK) {
        buffer_puts(fd_err->w, "shparse: cannot serialize the tree\n");
        buffer_flush(fd_err->w);
        return 1;
      }

      buffer_putsa(fd_out->w, &blob);
      buffer_flush(fd_out->w);
    } else
#endif
 
    if(script || comments.n) {
      struct ast a;

      ast_init(&a, fd_out->w, indent);
      a.loc = loc_mode & 1;
      a.range = loc_mode >> 1;
      a.j.bare_keys = bare_keys;
      a.j.single_quotes = single_quotes;
      a.j.hex_numbers = hex_numbers;
      a.j.minify = minify;

      a.comments = &comments;

      a.j.tab = tab;

      if(ndjson) {
        a.j.tab = 0;
        ast_ndjson(&a, script);
      } else if(width && !minify) {
        stralloc line;
        buffer b = BUFFER_INIT_SA(&line);

        /* written on one line first: a container's length has to be known before it */
        stralloc_init(&line);
        a.j.b = &b;
        a.j.indent = 0;
        a.j.tab = 0;
        ast_list(&a, script);
        buffer_flush(&b);

        a.j.b = fd_out->w;
        a.j.indent = indent;
        a.j.tab = tab;
        ast_wrap(&a.j, line.s, line.len, width);
        stralloc_free(&line);
        buffer_putc(fd_out->w, '\n');
        buffer_flush(fd_out->w);
      } else {
        ast_list(&a, script);
        buffer_putc(fd_out->w, '\n');
        buffer_flush(fd_out->w);
      }
    }
  }

  return 0;
}
#endif