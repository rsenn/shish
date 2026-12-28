#include "../byte.h"

static int
digit(char c) {
  return c >= '0' && c <= '9';
}

/* weight of s[i] outside digit runs: ~ < end < digit < letter < other */
static int
order(const char* s, size_t i, size_t n) {
  int c;

  if(i == n)
    return -1;

  c = (unsigned char)s[i];

  if(digit(c))
    return 0;

  if((c | 32) >= 'a' && (c | 32) <= 'z')
    return c;

  return c == '~' ? -2 : c + 256;
}

/* alternating runs: text by order(), numbers by value */
static int
runs(const char* a, size_t an, const char* b, size_t bn) {
  size_t i = 0, j = 0;

  while(i < an || j < bn) {
    int diff = 0;

    while((i < an && !digit(a[i])) || (j < bn && !digit(b[j]))) {
      int x = order(a, i, an), y = order(b, j, bn);

      if(x != y)
        return x - y;

      i++, j++;
    }

    while(i < an && a[i] == '0')
      i++;

    while(j < bn && b[j] == '0')
      j++;

    for(; i < an && j < bn && digit(a[i]) && digit(b[j]); i++, j++)
      if(!diff)
        diff = a[i] - b[j];

    if(i < an && digit(a[i]))
      return 1;

    if(j < bn && digit(b[j]))
      return -1;

    if(diff)
      return diff;
  }

  return 0;
}

/* length without the suffixes: (\.[A-Za-z~][A-Za-z0-9~]*)*$ */
static size_t
prefix(const char* s, size_t n) {
  size_t i = 0, len = 0;

  while(i < n) {
    len = ++i;

    while(i + 1 < n && s[i] == '.' && (((s[i + 1] | 32) >= 'a' && (s[i + 1] | 32) <= 'z') || s[i + 1] == '~'))
      for(i += 2; i < n && (digit(s[i]) || ((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z') || s[i] == '~'); i++) {
      }
  }

  return len;
}

/* 0 for ".", 1 for "..", 2 for other dot names, 3 for the rest */
static int
rank(const char* s, size_t n) {
  if(s[0] != '.')
    return 3;

  if(n == 1)
    return 0;

  return n == 2 && s[1] == '.' ? 1 : 2;
}

/* version order of GNU sort -V: <0, 0 or >0 */
int
byte_vercmp(const char* a, size_t an, const char* b, size_t bn) {
  size_t ap, bp;
  int r;

  if(!an || !bn)
    return (an != 0) - (bn != 0);

  r = rank(a, an) - rank(b, bn);

  if(r || (a[0] == '.' && rank(a, an) < 2))
    return r;

  ap = prefix(a, an);
  bp = prefix(b, bn);
  r = runs(a, ap, b, bp);

  return r || (ap == an && bp == bn) ? r : runs(a, an, b, bn);
}
