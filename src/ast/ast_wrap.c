#include "../ast.h"

/* bytes of the container opening at s, its close included; more than max if it does not end by then */
static size_t
ast_span(const char* s, size_t n, size_t max) {
  size_t i;
  int depth = 0;
  char q = 0;

  for(i = 0; i < n && i <= max; i++) {
    char c = s[i];

    if(q) {
      if(c == '\\')
        i++;
      else if(c == q)
        q = 0;
    } else if(c == '"' || c == '\'')
      q = c;
    else if(c == '{' || c == '[')
      depth++;
    else if((c == '}' || c == ']') && !--depth)
      return i + 1;
  }

  return max + 1;
}

/* rewrite the one-line document s (indent 0, not minified): a container that ends within
 * width columns stays on its line, the others get one item per line
 *
 *   struct json*  j       output buffer and indent
 *   const char*   s       the one-line document
 *   size_t        n       its length
 *   size_t        width   line width in bytes
 * ----------------------------------------------------------------------- */
void
ast_wrap(struct json* j, const char* s, size_t n, size_t width) {
  size_t i, len, col = 0;
  char q = 0;

  j->depth = 0;

  for(i = 0; i < n; i++) {
    char c = s[i];
    int brk = 0;

    if(q) {
      if(c == '\\')
        buffer_putc(j->b, c), col++, c = s[++i];
      else if(c == q)
        q = 0;
    } else if(c == '"' || c == '\'') {
      q = c;
    } else if(c == '{' || c == '[') {
      /* a pair "[1,2]" and an empty "[ ]" have no items to break between */
      int whole = i + 2 < n && (s[i + 1] != ' ' || s[i + 2] == '}' || s[i + 2] == ']');
      size_t max = whole ? n : width > col ? width - col : 0;

      if((len = ast_span(s + i, n - i, max)) <= max) {
        buffer_put(j->b, s + i, len);
        col += len;
        i += len - 1;
        continue;
      }

      j->depth++;
      brk = 1;
    } else if(c == ',') {
      brk = 1;
    } else if(c == ' ' && i + 1 < n && (s[i + 1] == '}' || s[i + 1] == ']')) {
      j->depth--;
      col = json_break(j);
      c = s[++i];
    }

    buffer_putc(j->b, c);
    col++;

    if(brk) {
      col = json_break(j);

      if(i + 1 < n && s[i + 1] == ' ')
        i++;
    }
  }
}
