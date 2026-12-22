#include <stddef.h>
#include <stdint.h>
#include "../fmt.h"

/* fmt_f64: printf-exact %f %e %g %a for a double.
 *
 * The value is expanded exactly as decimal digits (m * 2^e done on a
 * base-1e9 bignum), rounded half-to-even like glibc, then written.
 *
 *   char*   dst   output, NUL-terminated when cap > 0 (may be NULL)
 *   size_t  cap   size of dst
 *   double  d     value
 *   int     prec  digits after the point (sig. digits for g); < 0 means
 *                 6, or the exact hex digits for a
 *   char    mode  one of f F e E g G a A, plus 0x80 for the '#' flag
 *
 * returns the length the full output needs, even if cap cut it short.
 * ----------------------------------------------------------------------- */

#define LIMBS 100
#define BASE 1000000000u

typedef struct {
  uint32_t l[LIMBS];
  int n;
} big;

static void
big_mul(big* b, uint32_t m) {
  uint64_t c = 0;
  int i;

  for(i = 0; i < b->n; i++) {
    uint64_t t = (uint64_t)b->l[i] * m + c;

    b->l[i] = (uint32_t)(t % BASE);
    c = t / BASE;
  }

  while(c) {
    b->l[b->n++] = (uint32_t)(c % BASE);
    c /= BASE;
  }
}

static int
big_digits(const big* b, char* out) {
  int i, j, n = 0;
  char t[9];

  for(i = b->n - 1; i >= 0; i--) {
    uint32_t v = b->l[i];

    for(j = 8; j >= 0; j--) {
      t[j] = (char)('0' + v % 10);
      v /= 10;
    }

    for(j = 0; j < 9; j++)
      if(i < b->n - 1 || n || t[j] != '0' || (i == 0 && j == 8))
        out[n++] = t[j];
  }

  return n;
}

static size_t
put(char* dst, size_t cap, size_t pos, char c) {
  if(dst && pos + 1 < cap)
    dst[pos] = c;

  return pos + 1;
}

static size_t
put_s(char* dst, size_t cap, size_t pos, const char* s) {
  while(*s)
    pos = put(dst, cap, pos, *s++);

  return pos;
}

static int
nonzero(const char* s, int n) {
  while(n-- > 0)
    if(*s++ != '0')
      return 1;

  return 0;
}

/* round ds[0..*n) to `keep` digits, half to even; value is
 * d.ddd * 10^*dexp, and a carry out of the top raises *dexp */
static void
round_ds(char* ds, int* n, int* dexp, int keep) {
  int up, i;

  if(keep >= *n)
    return;

  if(keep <= 0) {
    up = keep == 0 && (ds[0] > '5' || (ds[0] == '5' && nonzero(ds + 1, *n - 1)));

    if(up) {
      ds[0] = '1';
      (*dexp)++;
    } else {
      ds[0] = '0';
      *dexp = 0;
    }

    *n = 1;
    return;
  }

  up = ds[keep] > '5' || (ds[keep] == '5' && (nonzero(ds + keep + 1, *n - keep - 1) || ((ds[keep - 1] - '0') & 1)));
  *n = keep;

  if(up) {
    for(i = keep - 1; i >= 0; i--) {
      if(ds[i] == '9')
        ds[i] = '0';
      else {
        ds[i]++;
        break;
      }
    }

    if(i < 0) {
      ds[0] = '1';

      for(i = 1; i < keep; i++)
        ds[i] = '0';

      (*dexp)++;
    }
  }
}

static size_t
emit_fixed(char* dst, size_t cap, size_t pos, const char* ds, int n, int dexp, int prec, int alt) {
  int i, j;

  if(dexp >= 0) {
    for(i = 0; i <= dexp; i++)
      pos = put(dst, cap, pos, i < n ? ds[i] : '0');
  } else
    pos = put(dst, cap, pos, '0');

  if(prec > 0 || alt) {
    pos = put(dst, cap, pos, '.');

    for(i = 1; i <= prec; i++) {
      j = dexp + i;
      pos = put(dst, cap, pos, j >= 0 && j < n ? ds[j] : '0');
    }
  }

  return pos;
}

static size_t
emit_exp(char* dst, size_t cap, size_t pos, const char* ds, int n, int dexp, int prec, char ec, int alt) {
  int i;
  char t[8];
  int tl = 0;

  pos = put(dst, cap, pos, ds[0]);

  if(prec > 0 || alt) {
    pos = put(dst, cap, pos, '.');

    for(i = 1; i <= prec; i++)
      pos = put(dst, cap, pos, i < n ? ds[i] : '0');
  }

  pos = put(dst, cap, pos, ec);
  pos = put(dst, cap, pos, dexp < 0 ? '-' : '+');

  if(dexp < 0)
    dexp = -dexp;

  do {
    t[tl++] = (char)('0' + dexp % 10);
    dexp /= 10;
  } while(dexp);

  if(tl < 2)
    t[tl++] = '0';

  while(tl)
    pos = put(dst, cap, pos, t[--tl]);

  return pos;
}

static size_t
emit_hex(char* dst, size_t cap, size_t pos, uint64_t bits, int prec, int upper, int alt) {
  unsigned eb = (unsigned)((bits >> 52) & 0x7ff);
  uint64_t frac = bits & ((1ULL << 52) - 1);
  unsigned lead = eb ? 1 : 0;
  int e = eb ? (int)eb - 1023 : (frac ? -1022 : 0);
  int nd = 13, i;
  const char* hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  char t[8];
  int tl = 0;

  /* frac stays aligned to 13 hex digits; rounding clears the low ones */
  if(prec < 0) {
    for(nd = 13; nd > 0 && !((frac >> (4 * (13 - nd))) & 0xf); nd--) {}
  } else if(prec < 13) {
    int sh = (13 - prec) * 4;
    uint64_t rem = frac & ((1ULL << sh) - 1), half = 1ULL << (sh - 1);
    int low = prec ? (int)((frac >> sh) & 1) : (int)lead;

    frac &= ~((1ULL << sh) - 1);
    nd = prec;

    if(rem > half || (rem == half && low)) {
      frac += 1ULL << sh;

      if(frac >> 52) {
        frac = 0;
        lead++;
      }
    }
  } else
    nd = prec;

  pos = put(dst, cap, pos, '0');
  pos = put(dst, cap, pos, upper ? 'X' : 'x');
  pos = put(dst, cap, pos, (char)('0' + lead));

  if(nd > 0 || alt) {
    pos = put(dst, cap, pos, '.');

    for(i = 0; i < nd; i++)
      pos = put(dst, cap, pos, i < 13 ? hex[(frac >> (4 * (12 - i))) & 0xf] : '0');
  }

  pos = put(dst, cap, pos, upper ? 'P' : 'p');
  pos = put(dst, cap, pos, e < 0 ? '-' : '+');

  if(e < 0)
    e = -e;

  do {
    t[tl++] = (char)('0' + e % 10);
    e /= 10;
  } while(e);

  while(tl)
    pos = put(dst, cap, pos, t[--tl]);

  return pos;
}

size_t
fmt_f64(char* dst, size_t cap, double d, int prec, char mode) {
  uint64_t bits = 0, m;
  const unsigned char* src = (const unsigned char*)&d;
  unsigned char* bp = (unsigned char*)&bits;
  unsigned eb;
  int neg, upper, alt = (unsigned char)mode >> 7, i, e, k, n, dexp, keep;
  char lower;
  char ds[LIMBS * 9 + 2];
  size_t pos = 0;
  big b;

  for(i = 0; i < (int)sizeof(double); i++)
    bp[i] = src[i];

  neg = (int)(bits >> 63);
  eb = (unsigned)((bits >> 52) & 0x7ff);
  m = bits & ((1ULL << 52) - 1);
  mode &= 0x7f;
  upper = mode >= 'A' && mode <= 'Z';
  lower = upper ? (char)(mode + ('a' - 'A')) : mode;

  if(neg)
    pos = put(dst, cap, pos, '-');

  if(eb == 0x7ff) {
    pos = put_s(dst, cap, pos, m ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf"));
    goto done;
  }

  if(lower == 'a') {
    pos = emit_hex(dst, cap, pos, bits, prec, upper, alt);
    goto done;
  }

  if(prec < 0)
    prec = 6;

  if(!eb && !m) {
    ds[0] = '0';
    n = 1;
    dexp = 0;
  } else {
    if(eb)
      m |= 1ULL << 52;

    e = eb ? (int)eb - 1075 : -1074;
    b.n = 0;

    while(m) {
      b.l[b.n++] = (uint32_t)(m % BASE);
      m /= BASE;
    }

    k = 0;

    if(e >= 0) {
      for(; e >= 29; e -= 29)
        big_mul(&b, 1u << 29);

      if(e)
        big_mul(&b, 1u << e);
    } else {
      k = -e;

      for(e = k; e >= 13; e -= 13)
        big_mul(&b, 1220703125u);

      for(; e > 0; e--)
        big_mul(&b, 5);
    }

    n = big_digits(&b, ds);
    dexp = n - 1 - k;
  }

  if(lower == 'f') {
    keep = dexp + 1 + prec;
    round_ds(ds, &n, &dexp, keep);
    pos = emit_fixed(dst, cap, pos, ds, n, dexp, prec, alt);
  } else if(lower == 'e') {
    round_ds(ds, &n, &dexp, prec + 1);
    pos = emit_exp(dst, cap, pos, ds, n, dexp, prec, upper ? 'E' : 'e', alt);
  } else {
    int p = prec ? prec : 1;

    round_ds(ds, &n, &dexp, p);

    if(!alt)
      while(n > 1 && ds[n - 1] == '0')
        n--;

    keep = alt ? p : n; /* digits shown: all p with '#', else the trimmed ones */

    if(dexp < -4 || dexp >= p)
      pos = emit_exp(dst, cap, pos, ds, n, dexp, keep - 1, upper ? 'E' : 'e', alt);
    else
      pos = emit_fixed(dst, cap, pos, ds, n, dexp, keep - 1 - dexp > 0 ? keep - 1 - dexp : 0, alt);
  }

done:
  if(dst && cap)
    dst[pos < cap ? pos : cap - 1] = '\0';

  return pos;
}
