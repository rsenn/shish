#include "../expand.h"
#include "../fd.h"
#include "../parse.h"
#include "../redir.h"
#include "../source.h"
#include "../tree.h"

/* collect a backquoted command substitution's raw source text and
 * consume its closing (unescaped) backquote, honoring POSIX 2.6.3: a
 * backslash keeps its literal meaning inside backquotes except before
 * '$', '`', or '\\', which it un-escapes; inside double quotes (or a
 * here-document) '\"' is un-escaped too.
 * ----------------------------------------------------------------------- */
static int
parse_bquoted_raw(struct parser* p, stralloc* raw, int dquoted) {
  char c;

  for(;;) {
    if(source_peek(&c) <= 0)
      return -1;

    if(c == '`') {
      parse_skip(p);
      return 0;
    }

    if(c == '\\') {
      char nextc;

      if(source_next(&nextc) <= 0)
        return -1;

      if(nextc != '$' && nextc != '`' && nextc != '\\' && !(dquoted && nextc == '"'))
        stralloc_catc(raw, '\\');

      c = nextc;
    }

    stralloc_catc(raw, c);
    parse_skip(p);
  }
}

/* parse backquoted commands
 * ----------------------------------------------------------------------- */
int
parse_bquoted(struct parser* p) {
  char c;
  int bquote;
  union node* cmds;
  struct nredir* outer_here;
  struct parser subp;

  if(p->tok == T_NAME)
    p->tok = T_WORD;

  if(source_peek(&c) <= 0)
    return -1;

  bquote = c != '(';

  if(!bquote) {
    if(source_next(&c) <= 0) {
      p->tok = T_EOF;
      parse_error(p, T_RP);
      return -1;
    }
    /*
        if(c == '(')
          return parse_arith(p);*/

    parse_init(&subp, p->quot == Q_DQUOTED ? P_NOALIAS : P_DEFAULT); /* "$(echo x)": no aliases */

    /* here-documents opened inside "$( )" take their bodies from the lines inside it; the
       ones already pending outside wait for the newline after the closing parenthesis */
    outer_here = redir_list;
    redir_list = NULL;
    cmds = parse_compound_list(&subp, T_RP);
    redir_list = outer_here;

    /* the list stopped at the end of input, not at the ")" */
    if(subp.tok == T_EOF && !parse_aborted) {
      parse_error(&subp, T_RP);

      if(cmds)
        tree_free(cmds);

      cmds = NULL;
    }

    stralloc_free(&subp.sa);
    p->failed |= subp.failed;

    if(cmds == NULL)
      return -1;
  } else {
    /* a backquoted substitution can't be recursively parsed off the
       live source like "$( )" above: '`' both opens and closes it, so
       a nested one (e.g. `echo \`echo inner\``) is only distinguished
       via escaping. Collect and unescape the whole body first, then
       reparse it as its own independent script. */
    stralloc raw;
    struct source src;
    struct fd fd;
    unsigned int line = source->position.line;
    struct location start;

    parse_skip(p);
    start = source->position; /* where the text after the opening backquote begins */
    stralloc_init(&raw);

    if(parse_bquoted_raw(p, &raw, p->quot == Q_DQUOTED || (p->flags & P_HERE))) {
      stralloc_free(&raw);
      p->tok = T_EOF;
      parse_error(p, 0);
      return -1;
    }

    source_buffer(&src, &fd, raw.s, raw.len);
    src.position.line = line;
    src.position.column = start.column;
    src.position.offset = start.offset;
    parse_init(&subp, p->quot == Q_DQUOTED ? P_NOALIAS : P_DEFAULT); /* "$(echo x)": no aliases */

    cmds = parse_compound_list(&subp, T_EOF);

    /* anything but the end of the text stopped the list: a syntax error */
    if(parse_gettok(&subp, P_DEFAULT) != T_EOF) {
      parse_error(&subp, 0);

      if(cmds)
        tree_free(cmds);

      cmds = NULL;
    }

    stralloc_free(&subp.sa);
    p->failed |= subp.failed;

    source_popfd(&fd);
    stralloc_free(&raw);

    if(cmds == NULL)
      return -1;
  }

  parse_newnode(p, N_ARGCMD);
  p->node->nargcmd.flag = (bquote ? S_BQUOTE : 0) | p->quot;
  p->node->nargcmd.list = cmds;

  return 0;
}
