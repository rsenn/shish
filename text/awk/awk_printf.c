/* awk's printf/sprintf: parses the format itself (flags/width/
 * precision, '*' for either) and formats each conversion with the
 * lib/fmt integer routines and fmt_f64; no libc printf involved. */
#include "awk_internal.h"
#include "../../lib/str.h"
#include "../../lib/byte.h"
#include "../../lib/alloc.h"
#include "../../lib/fmt.h"

static awk_cell
next_arg(struct awk_state* st, struct anode** argp) {
  awk_cell c;

  byte_zero(&c, sizeof(c));

  if(!*argp)
    return c;

  c = awk_eval(st, *argp);
  *argp = (*argp)->next;
  return c;
}

/* one field: prefix + body, padded to width with spaces (left or right)
 * or, with zero, with '0' between prefix and body. */
static void
put_field(stralloc* out, const char* pre, size_t pl, const char* body, size_t bl, int left, int zero, long width) {
  size_t pad = width > 0 && (size_t)width > pl + bl ? (size_t)width - pl - bl : 0;

  if(!left && !zero)
    while(pad--)
      stralloc_catc(out, ' ');

  stralloc_catb(out, pre, pl);

  if(!left && zero)
    while(pad--)
      stralloc_catc(out, '0');

  stralloc_catb(out, body, bl);

  if(left)
    while(pad--)
      stralloc_catc(out, ' ');
}

/* an integer: precision is the minimum digit count (and turns the 0
 * flag off), "%.0d" of 0 has no digits, alt_oct forces a leading 0. */
static void
put_int(stralloc* out, const char* pre, char* digits, size_t n, int isz, int alt_oct, int left, int zero, long width, long prec) {
  size_t lead = 0, i;
  char* z;

  if(prec >= 0) {
    zero = 0;

    if(prec == 0 && isz)
      n = 0;
    else if((size_t)prec > n)
      lead = (size_t)prec - n;
  }

  if(alt_oct && lead == 0 && (n == 0 || digits[0] != '0'))
    lead = 1;

  z = alloc(lead + n + 1);

  for(i = 0; i < lead; i++)
    z[i] = '0';

  byte_copy(z + lead, n, digits);
  put_field(out, pre, str_len(pre), z, lead + n, left, zero, width);
  alloc_free(z);
}

int
awk_sprintf(struct awk_state* st, stralloc* out, const char* fmt, size_t fmtlen, struct anode* args) {
  const char* p = fmt;
  const char* end = fmt + fmtlen;

  while(p < end) {
    int left = 0, plus = 0, space = 0, zero = 0, alt = 0;
    long width = -1, prec = -1;
    int haswidth = 0, hasprec = 0;
    char conv;
    const char* specstart = p;

    if(*p != '%') {
      stralloc_catc(out, *p);
      p++;
      continue;
    }

    p++;

    if(p < end && *p == '%') {
      stralloc_catc(out, '%');
      p++;
      continue;
    }

    for(; p < end; p++) {
      if(*p == '-')
        left = 1;
      else if(*p == '+')
        plus = 1;
      else if(*p == ' ')
        space = 1;
      else if(*p == '0')
        zero = 1;
      else if(*p == '#')
        alt = 1;
      else
        break;
    }

    if(p < end && *p == '*') {
      awk_cell c = next_arg(st, &args);

      width = (long)awk_tonum(st, &c);
      haswidth = 1;
      p++;

      if(width < 0) {
        left = 1;
        width = -width;
      }
    } else {
      int any = 0;
      long w = 0;

      while(p < end && *p >= '0' && *p <= '9') {
        w = w * 10 + (*p - '0');
        p++;
        any = 1;
      }

      if(any) {
        width = w;
        haswidth = 1;
      }
    }

    if(p < end && *p == '.') {
      p++;
      hasprec = 1;

      if(p < end && *p == '*') {
        awk_cell c = next_arg(st, &args);

        prec = (long)awk_tonum(st, &c);
        p++;

        if(prec < 0) {
          hasprec = 0;
          prec = -1;
        }
      } else {
        long pr = 0;

        while(p < end && *p >= '0' && *p <= '9') {
          pr = pr * 10 + (*p - '0');
          p++;
        }

        prec = pr;
      }
    }

    /* clamp: keeps both the spec buffer below and the per-conversion
       output allocation (48/64 + width/prec) from an absurd %*d
       argument turning into a multi-gigabyte alloc() */
    if(haswidth && width > 100000)
      width = 100000;
    if(hasprec && prec > 100000)
      prec = 100000;

    if(p >= end) {
      /* trailing lone '%' or an unterminated spec: emit literally */
      stralloc_catb(out, specstart, (size_t)(end - specstart));
      break;
    }

    conv = *p++;

    switch(conv) {
      case 'd':
      case 'i': {
        awk_cell c = next_arg(st, &args);
        long long v = (long long)awk_tonum(st, &c);
        char digits[64];
        const char* sign = v < 0 ? "-" : plus ? "+" : space ? " " : "";

        put_int(out, sign, digits, fmt_ulonglong(digits, v < 0 ? -(uint64)v : (uint64)v), v == 0, 0, left, zero, width, prec);
        break;
      }

      case 'o':
      case 'x':
      case 'X':
      case 'u': {
        awk_cell c = next_arg(st, &args);
        unsigned long long v = (unsigned long long)(long long)awk_tonum(st, &c);
        char digits[64];
        size_t n;
        const char* pre = "";

        if(conv == 'o')
          n = fmt_8longlong(digits, v);
        else if(conv == 'u')
          n = fmt_ulonglong(digits, v);
        else {
          n = fmt_xlonglong(digits, v);

          if(conv == 'X') {
            size_t i;

            for(i = 0; i < n; i++)
              if(digits[i] >= 'a' && digits[i] <= 'f')
                digits[i] -= 'a' - 'A';
          }

          if(alt && v)
            pre = conv == 'X' ? "0X" : "0x";
        }

        put_int(out, pre, digits, n, v == 0, alt && conv == 'o', left, zero, width, prec);
        break;
      }

      case 'e':
      case 'E':
      case 'f':
      case 'F':
      case 'g':
      case 'G':
      case 'a':
      case 'A': {
        awk_cell c = next_arg(st, &args);
        double v = awk_tonum(st, &c);
        char buf[128];
        size_t n = fmt_f64(buf, sizeof(buf), v, hasprec ? (int)prec : -1, (char)(conv | (alt ? 0x80 : 0)));
        const char* sign = "";
        const char* body = buf;
        char* big = NULL;
        int fin;

        if(n >= sizeof(buf)) {
          big = alloc(n + 1);
          fmt_f64(big, n + 1, v, hasprec ? (int)prec : -1, (char)(conv | (alt ? 0x80 : 0)));
          body = big;
        }

        if(body[0] == '-') {
          sign = "-";
          body++;
          n--;
        } else if(plus)
          sign = "+";
        else if(space)
          sign = " ";

        fin = (body[0] | 0x20) == 'i' || (body[0] | 0x20) == 'n';
        if(fin) {
          /* gawk: +inf -inf +nan -nan, always signed, never padded */
          put_field(out, buf[0] == '-' ? "-" : "+", 1, body, n, 0, 0, 0);
        } else
          put_field(out, sign, str_len(sign), body, n, left, zero, width);

        if(big)
          alloc_free(big);
        break;
      }

      case 'c': {
        awk_cell c = next_arg(st, &args);
        char ch;

        if(c.type == CELL_STR || c.type == CELL_STRNUM)
          ch = c.str && c.str[0] ? c.str[0] : 0;
        else
          ch = (char)(int)awk_tonum(st, &c);

        /* %c ignores precision and flags but '-' */
        put_field(out, "", 0, &ch, 1, left, 0, width);
        break;
      }

      case 's': {
        awk_cell c = next_arg(st, &args);
        const char* s = awk_tostr(st, &c, 0);
        size_t n = str_len(s);

        if(hasprec && (size_t)prec < n)
          n = (size_t)prec;

        put_field(out, "", 0, s, n, left, 0, width);
        break;
      }

      default:
        /* unknown conversion: emit the spec text literally, no argument consumed */
        stralloc_catb(out, specstart, (size_t)(p - specstart));
        break;
    }
  }

  return 0;
}
