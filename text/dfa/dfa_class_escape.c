#include "dfa_prog.h"
#include "../../lib/byteset.h"

/* adds the class of the escape \c (d D w W s S) to set; 0 if c is none */
int
dfa_class_escape(unsigned char set[32], int c) {
  unsigned char one[32];
  int i, l = c | 32;

  if(l != 'd' && l != 'w' && l != 's')
    return 0;

  byteset_zero(one);
  byteset_class(one, l == 'd' ? "digit" : l == 'w' ? "alnum" : "space", 5);

  if(l == 'w')
    byteset_add(one, '_');

  if(c != l)
    byteset_invert(one);

  for(i = 0; i < 32; i++)
    set[i] |= one[i];

  return 1;
}
