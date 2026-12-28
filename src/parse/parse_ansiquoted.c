#include "../parse.h"
#include "../source.h"
#include "../tree.h"
#include "../../lib/scan.h"

/* append one literal byte to the word */
static void
parse_ansibyte(struct parser* p, char c) {
  if(parse_isesc(c))
    stralloc_catc(&p->sa, '\\');

  stralloc_catc(&p->sa, c);
}

/* append the value of the next digits of the given base (8 or 16) to n */
static unsigned
parse_ansidigits(unsigned n, unsigned base, int max) {
  char c;
  unsigned d;

  while(max-- > 0 && source_peek(&c) > 0 && (d = (unsigned char)scan_fromhex((unsigned char)c)) < base) {
    n = n * base + d;
    source_skip();
  }

  return n;
}

/* $'...' (POSIX 2.2.4): decode the escapes into literal, single-quoted text.
 *   unknown escape   the backslash and the byte stay
 *   NUL byte         drops the rest, up to the closing quote
 *   end of input     leaves p->quot set: parse_word() reports the error
 * ----------------------------------------------------------------------- */
int
parse_ansiquoted(struct parser* p) {
  int nul = 0;
  char c, x;

  p->quot = Q_SQUOTED;

  while(source_get(&c) > 0) {
    unsigned ch = (unsigned char)c;
    int keep = 0;

    if(c == '\'') {
      parse_string(p, 0);
      p->quot = Q_UNQUOTED;
      return 0;
    }

    if(c == '\\') {
      if(source_get(&c) <= 0)
        break;

      ch = (unsigned char)c;

      switch(c) {
        case '\'':
        case '"':
        case '\\': break;
        case 'a': ch = '\a'; break;
        case 'b': ch = '\b'; break;
        case 'E':
        case 'e': ch = 033; break;
        case 'f': ch = '\f'; break;
        case 'n': ch = '\n'; break;
        case 'r': ch = '\r'; break;
        case 't': ch = '\t'; break;
        case 'v': ch = '\v'; break;

        case 'c':
          if((keep = source_peek(&x) <= 0 || x == '\''))
            break;

          source_skip();

          /* "\c\\" is FS */
          if(x == '\\' && source_peek(&c) > 0 && c == '\\')
            source_skip();

          ch = x == '?' ? 0x7f : x & 0x1f;
          break;

        case 'x':
          if(!(keep = source_peek(&x) <= 0 || (unsigned char)scan_fromhex((unsigned char)x) >= 16))
            ch = parse_ansidigits(0, 16, 2);

          break;

        default:
          if(!(keep = c < '0' || c > '7'))
            ch = parse_ansidigits(c - '0', 8, 2);

          break;
      }
    }

    nul |= !(unsigned char)ch;

    if(!nul) {
      if(keep)
        parse_ansibyte(p, '\\');

      parse_ansibyte(p, ch);
    }
  }

  return -1;
}
