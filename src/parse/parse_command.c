#include "../parse.h"
#include "../trace.h"
#include "../tree.h"
#include "../source.h"
#include "../fd.h"
#include "../expand.h"
#include "../sh.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"

/* parse a compound- or a simple-command
 * (pipeline and lists are done outside this)
 * ----------------------------------------------------------------------- */
union node*
parse_command(struct parser* p, int tempflags) {
  enum tok_flag tok;
  union node *command = 0, **rptr;
  char c = 0;

  switch((tok = parse_gettok(p, tempflags))) {
    /* T_FOR begins an iteration statement */
    case T_FOR: command = parse_for(p); break;

    /* T_IF begins a case match statement */
    case T_CASE: command = parse_case(p); break;

    /* T_IF begins a conditional statement */
    case T_IF: command = parse_if(p); break;

    /* T_WHILE/T_UNTIL begin a for-loop statement */
    case T_WHILE:
    case T_UNTIL: command = parse_loop(p); break;

    /* T_LP/T_BEGIN start a grouping compound. Backgrounding a compound
       command is handled uniformly for every node kind by
       parse_list(), which sets ->ngrp.bgnd on whatever and-or-list it
       got back -- push the token back rather than consuming it here,
       so a trailing '&' stays pending for parse_list() to see. */
    case T_LP:
    case T_BEGIN:
      p->pushback++;
      command = parse_grouping(p, 0);
      break;

    /* handle simple commands */
    case T_NAME: {
      int function = 0;

      parse_skipspace(p);

#if PARSE_EXTENDED
      /* "function name [()] body": the name takes the keyword's place */
      if(parse_extended && p->tree && p->tree->id == N_ARGSTR && !(p->tree->nargstr.flag & (S_TABLE | S_ESCAPED)) &&
         str_equal(p->tree->nargstr.stra.s, "function") && source_peek(&c) > 0 && byte_chr(";&|<>()\n", 8, c) == 8) {
        if(!(parse_gettok(p, P_DEFAULT) & (T_NAME | T_WORD)) || !p->tree || p->tree->id != N_ARGSTR) {
          parse_error(p, T_NAME);
          return NULL;
        }

        function = 1;
        parse_skipspace(p);
      }
#endif

      if(source_peek(&c) > 0 && c == '(') {
        char ch[2];
        unsigned i = 1;

        /* "name ( )": blanks may sit between the parentheses */
        while(source_peekn(ch, i) > 0 && (ch[0] == ' ' || ch[0] == '\t'))
          i++;

        if(ch[0] == ')') {
          while(i-- > 0)
            parse_skip(p);

          parse_skip(p);
          function = 1;
        }
      }

      if(function) {
        union node* word;

        p->pushback++;
        parse_gettok(p, P_DEFAULT);
        word = p->tree;
        p->tree = p->node = NULL;
        return parse_function(p, word);
      }
    }
      /* fall through */

    case T_WORD:
    case T_REDIR:
    case T_ASSIGN:
      p->pushback++;
      command = parse_simple_command(p);

      /* its redirections belong to the body, parse_function() has read them */
      if(command && command->id == N_FUNCTION)
        return command;

      break;

    /* it wasn't a compound command, return now */
    default:
      command = 0;
      p->pushback++;
      return NULL;
  }

  if(command) {
    /* they all can have redirections, so parse these now */
    rptr = &command->ncmd.rdir;

    /*
     * in the case of a simple command there are maybe already
     * redirections in the list (because in a simple command they
     * can appear between arguments), so skip to the end of the list.
     */
    while(*rptr)
      tree_skip(rptr);

    while(parse_gettok(p, P_DEFAULT) & T_REDIR)
      tree_move(p->tree, rptr);
  }

  p->pushback++;

  TRACE(TRACE_PARSE, "command", trace_kind("kind", command ? command->id : -1));

  return command;
}
