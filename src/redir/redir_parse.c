#include "../parse.h"
#include "../redir.h"
#include "../source.h"
#include "../tree.h"

/* parse a redirection word according to 3.7
 *
 * [n]<operator>word
 *
 * input operators: <, <<, <<-, <&, <>
 * output operators: >, >>, >|, >, <>
 *
 * store [n] in word_rfd, <operator> stuff in word_rflags,
 * and 'word' in word_rfile
 *
 * ----------------------------------------------------------------------- */
int
redir_parse(struct parser* p, int rf, int fd) {
  enum tok_flag tok;
  /* initialize fd to 0 for input, 1 for output */
  char c;

  if(fd == -1)
    fd = rf;

  /* get next character */
  source_peek(&c);
  stralloc_catc(&p->sa, c);

  if(source_next(&c) <= 0)
    return T_EOF;

  /* parse input redirection operator (3.7.1) */
  if(rf & R_IN) {
    switch(c) {
      /* << is here-doc (3.7.4) */
      case '<':
        stralloc_catb(&p->sa, &c, 1);

        if(source_next(&c) <= 0)
          return T_EOF;

#if PARSE_EXTENDED
        /* <<< is a here-string */
        if(c == '<' && parse_extended) {
          rf |= R_HERESTR;
          stralloc_catc(&p->sa, c);
          source_skip();
          break;
        }
#endif

        rf |= R_HERE;

        /* <<- means strip leading tabs and trailing whitespace */
        if(c == '-') {
          rf |= R_STRIP;
          stralloc_catc(&p->sa, c);
          source_skip();
        }

        /* do not subst delimiter for here-docs because
           here-docs are parsed before any expansion is done */
        p->flags |= P_NOSUBST;
        break;

      /* <& dups input file descriptor (3.7.5) */
      case '&':
        rf |= R_DUP;
        stralloc_catc(&p->sa, c);
        source_skip();
        break;

      /* <> opens file r/w (3.7.7) */
      case '>':
        rf |= R_OUT;
        stralloc_catc(&p->sa, c);
        source_skip();
        rf |= R_OPEN;
        break;

      /* < opens input file */
      default: rf |= R_OPEN; break;
    }
  }

  /* parse output redirection operator (3.7.2) -- skip if R_IN already
     consumed the operator (e.g., <>file), otherwise the second '>' of <>
     would be misread as the append marker of >> */
  else if(rf & R_OUT) {
    switch(c) {
      /* >& is dup2() (3.7.6) */
      case '&':
        rf |= R_DUP;
        stralloc_catc(&p->sa, c);
        source_skip();
        break;

      /* >> is appending-mode (3.7.3) */
      case '>':
        rf |= R_APPEND | R_OPEN;
        stralloc_catc(&p->sa, c);
        source_skip();
        break;

      /* >| is no-clobbering-mode */
      case '|':
        rf |= R_CLOBBER;
        stralloc_catc(&p->sa, c);
        source_skip();

      /* > opens output file */
      default: rf |= R_OPEN; break;
    }
  }

  /* the operand is never an alias; the command word after it still may be */
  {
    unsigned alias_ok = p->alias_ok;

    p->alias_ok = 0;
    tok = parse_gettok(p, P_DEFAULT);
    p->alias_ok = alias_ok;
  }

  if(tok & (T_NAME | T_WORD)) {
    union node* node;

    node = tree_newnode(N_REDIR);
    node->nredir.flag = rf;
    node->nredir.fdes = fd;
    node->nredir.word = p->tree;
    p->tree = node;

    if(node->nredir.flag & R_HERE)
      redir_addhere(&node->nredir);

    p->tok = T_REDIR;
    return 1;
  }

  p->tok = tok;
  parse_error(p, T_NAME);
  return 0;
}
