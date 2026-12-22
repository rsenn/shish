#include <stddef.h>
#include <stdint.h>
#include "../fmt.h"

static uint64_t
f64_bits(double d)
{
  uint64_t u = 0;
  const unsigned char *src = (const unsigned char *)&d;
  unsigned char *dst = (unsigned char *)&u;
  size_t i;

  for(i = 0; i < sizeof(double); i++)
    dst[i] = src[i];
  return u;
}

static double
bits_f64(uint64_t u)
{
  double d = 0.0;
  const unsigned char *src = (const unsigned char *)&u;
  unsigned char *dst = (unsigned char *)&d;
  size_t i;

  for(i = 0; i < sizeof(double); i++)
    dst[i] = src[i];
  return d;
}

static size_t
put_str(char *dst, size_t cap, size_t pos, const char *s, size_t len)
{
  size_t i;

  if(!dst || cap == 0)
    return pos + len;
  for(i = 0; i < len && pos + 1 < cap; i++)
    dst[pos++] = s[i];
  dst[pos < cap ? pos : cap - 1] = '\0';
  return pos + (len - i);
}

static size_t
put_char(char *dst, size_t cap, size_t pos, char ch)
{
  return put_str(dst, cap, pos, &ch, 1);
}

static double
pow10_u(int exp10)
{
  static const double pos_p[] = {
    1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256
  };
  static const double neg_p[] = {
    1e-1, 1e-2, 1e-4, 1e-8, 1e-16, 1e-32, 1e-64, 1e-128, 1e-256
  };
  double acc = 1.0;
  unsigned int e;
  int i = 0;

  if(exp10 == 0)
    return 1.0;
  if(exp10 > 0) {
    e = (unsigned int)exp10;
    while(e && i < 9) {
      if(e & 1u)
        acc *= pos_p[i];
      e >>= 1u;
      i++;
    }
    return acc;
  }
  e = (unsigned int)(-(exp10 + 1)) + 1u;
  while(e && i < 9) {
    if(e & 1u)
      acc *= neg_p[i];
    e >>= 1u;
    i++;
  }
  return acc;
}

static int
ilog10_bits(uint64_t mag_bits)
{
  uint64_t frac = mag_bits & ((1ULL << 52) - 1ULL);
  unsigned int eb = (unsigned int)((mag_bits >> 52) & 0x7ffU);
  int e2;
  int est;
  double mag;

  if(mag_bits == 0)
    return 0;
  if(eb == 0) {
    int shift = 0;
    while((frac & (1ULL << 51)) == 0) {
      frac <<= 1;
      shift++;
    }
    e2 = -1022 - shift;
  } else {
    e2 = (int)eb - 1023;
  }

  /* ~log10(2) * 2^16 = 19728; integer floor estimate before exact check */
  est = (e2 * 19728) >> 16;
  mag = bits_f64(mag_bits);
  while(est > -308 && mag < pow10_u(est))
    est--;
  while(est < 308 && mag >= pow10_u(est + 1))
    est++;
  return est;
}

static size_t
fmt_fixed_raw(char *dst, size_t cap, double mag, int prec, int alt, int trim_zeros)
{
  char tmp[64];
  size_t pos = 0;

  if(prec < 0)
    prec = 6;
  if(prec > 15)
    prec = 15;

  if(prec == 0) {
    uint64_t r = (uint64_t)(mag + 0.5);
    size_t n = fmt_ulonglong(tmp, r);
    pos = put_str(dst, cap, pos, tmp, n);
    if(alt)
      pos = put_char(dst, cap, pos, '.');
    return pos;
  }

  {
    double scale = pow10_u(prec);
    double scaled = mag * scale + 0.5;
    uint64_t int_part;
    uint64_t frac_part;
    size_t frac_len;
    size_t i;

    if(scaled >= 18446744073709551616.0)
      return put_str(dst, cap, pos, "inf", 3);

    int_part = (uint64_t)(scaled / scale);
    frac_part = (uint64_t)(scaled - (double)int_part * scale);
    if(frac_part >= (uint64_t)scale) {
      int_part += 1;
      frac_part = 0;
    }

    pos = put_str(dst, cap, pos, tmp, fmt_ulonglong(tmp, int_part));
    frac_len = fmt_ulong0(tmp, frac_part, (size_t)prec);
    if(frac_len > (size_t)prec)
      frac_len = (size_t)prec;
    if(trim_zeros && !alt) {
      while(frac_len > 0 && tmp[frac_len - 1] == '0')
        frac_len--;
    }
    if(frac_len > 0 || alt) {
      pos = put_char(dst, cap, pos, '.');
      for(i = 0; i < frac_len; i++)
        pos = put_char(dst, cap, pos, tmp[i]);
    }
  }
  return pos;
}

static size_t
fmt_exp_raw(char *dst, size_t cap, uint64_t mag_bits, int prec, char e_char, int alt, int trim_zeros)
{
  double mag = bits_f64(mag_bits);
  int exp10 = (mag_bits == 0) ? 0 : ilog10_bits(mag_bits);
  double norm = (mag_bits == 0) ? 0.0 : (mag / pow10_u(exp10));
  size_t pos;
  char ebuf[16];
  size_t elen = 0;

  if(norm >= 10.0) {
    norm /= 10.0;
    exp10 += 1;
  } else if(mag_bits != 0 && norm < 1.0) {
    norm *= 10.0;
    exp10 -= 1;
  }

  pos = fmt_fixed_raw(dst, cap, norm, prec, alt, trim_zeros);
  pos = put_char(dst, cap, pos, e_char);
  ebuf[elen++] = (exp10 < 0) ? '-' : '+';
  if(exp10 < 0)
    exp10 = -exp10;
  elen += fmt_ulong0(ebuf + elen, (unsigned long)exp10, exp10 < 100 ? 2 : 3);
  return put_str(dst, cap, pos, ebuf, elen);
}

size_t
fmt_f64(char *dst, size_t cap, double d, int prec, char mode)
{
  uint64_t bits = f64_bits(d);
  uint64_t mag_bits = bits & ~(1ULL << 63);
  unsigned int eb = (unsigned int)((bits >> 52) & 0x7ffU);
  uint64_t frac = bits & ((1ULL << 52) - 1ULL);
  int neg = (bits >> 63) != 0;
  int upper = (mode == 'F' || mode == 'E' || mode == 'G');
  char lower = upper ? (char)(mode + ('a' - 'A')) : mode;
  size_t pos = 0;

  if(dst && cap > 0)
    dst[0] = '\0';

  if(eb == 0x7ffU && frac != 0)
    return put_str(dst, cap, 0, upper ? "NAN" : "nan", 3);

  if(neg)
    pos = put_char(dst, cap, pos, '-');

  if(eb == 0x7ffU)
    return put_str(dst, cap, pos, upper ? "INF" : "inf", 3);

  if(lower == 'e')
    return pos + fmt_exp_raw(dst + pos, cap > pos ? cap - pos : 0, mag_bits, prec, upper ? 'E' : 'e', 0, 0);

  if(lower == 'g') {
    int p = (prec <= 0) ? 1 : prec;
    int exp10 = (mag_bits == 0) ? 0 : ilog10_bits(mag_bits);
    if(exp10 < -4 || exp10 >= p)
      return pos + fmt_exp_raw(dst + pos, cap > pos ? cap - pos : 0, mag_bits, p - 1, upper ? 'E' : 'e', 0, 1);
    return pos + fmt_fixed_raw(dst + pos, cap > pos ? cap - pos : 0, bits_f64(mag_bits), p - 1 - exp10, 0, 1);
  }

  return pos + fmt_fixed_raw(dst + pos, cap > pos ? cap - pos : 0, bits_f64(mag_bits), prec, 0, 0);
}
