#include "builtin_config.h"

#if BUILTIN_SEQ

#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../lib/fmt.h"
#include "../../../lib/scan.h"
#include "../../../lib/str.h"
#include "../../../lib/uint64.h"

const char help_seq[] = "    Print a sequence of integers.\n"
                        "\n"
                        "    -f format       print each number with a printf format holding one\n"
                        "                    %a %e %f or %g directive (%% is a \"%\")\n"
                        "    -s sep          separate the numbers with sep (default: newline)\n"
                        "    -w              pad with zeros to equal width\n"
                        "\n"
                        "    first incr last first and incr default to 1; incr may be negative\n";

/* v, zero-padded after the sign to width columns */
static void
put_num(buffer* o, int64 v, size_t width) {
  char buf[FMT_ULONG + 1];
  const char* d = buf;
  size_t len = fmt_longlong(buf, v), i;

  if(*d == '-') {
    buffer_putc(o, '-');
    d++;
    len--;

    if(width)
      width--;
  }

  for(i = len; i < width; i++)
    buffer_putc(o, '0');

  buffer_put(o, d, len);
}

#define SEQ_MAXPREC 400 /* keeps a converted number within put_fmt()'s buffer */

/* the one directive of a -f format */
struct seq_format {
  const char *prefix, *suffix; /* text around the directive */
  size_t width;
  int prec; /* -1: not given */
  char conv;
  unsigned left : 1;
  unsigned plus : 1;
  unsigned space : 1;
  unsigned alt : 1;
  unsigned zero : 1;
};

static const char*
parse_uint(const char* s, size_t* v) {
  for(*v = 0; *s >= '0' && *s <= '9'; s++)
    if(*v < 1000000)
      *v = *v * 10 + (*s - '0');

  return s;
}

/* the first '%' that is not part of "%%", or the terminating NUL */
static const char*
find_directive(const char* s) {
  for(; *s; s++)
    if(*s == '%') {
      if(s[1] != '%')
        break;

      s++;
    }

  return s;
}

/* returns NULL, or why the format can't be used */
static const char*
parse_format(const char* s, struct seq_format* f) {
  size_t prec;

  f->prefix = s;
  s = find_directive(s);

  if(!*s)
    return "format has no % directive";

  for(s++; *s; s++) {
    if(*s == '-')
      f->left = 1;
    else if(*s == '+')
      f->plus = 1;
    else if(*s == ' ')
      f->space = 1;
    else if(*s == '#')
      f->alt = 1;
    else if(*s == '0')
      f->zero = 1;
    else if(*s != '\'')
      break;
  }

  s = parse_uint(s, &f->width);
  f->prec = -1;

  if(*s == '.') {
    s = parse_uint(s + 1, &prec);

    if(prec > SEQ_MAXPREC)
      return "precision too large";

    f->prec = prec;
  }

  if(*s == 'L')
    s++;

  if(!"aAeEfFgG"[str_chr("aAeEfFgG", *s)])
    return "format has an unknown % directive";

  f->conv = *s++;
  f->suffix = s;

  if(*find_directive(s))
    return "format has too many % directives";

  return NULL;
}

/* literal text of a format up to its directive, "%%" printed as "%" */
static void
put_text(buffer* o, const char* s) {
  for(; *s; s++) {
    if(*s == '%') {
      if(s[1] != '%')
        break;

      s++;
    }

    buffer_putc(o, *s);
  }
}

static void
put_pad(buffer* o, char c, size_t n) {
  while(n--)
    buffer_putc(o, c);
}

static void
put_fmt(buffer* o, int64 v, const struct seq_format* f) {
  char buf[512];
  const char* d = buf;
  size_t n = fmt_f64(buf, sizeof(buf), (double)v, f->prec, (char)(f->conv | (f->alt ? 0x80 : 0))), pad;
  char sign = f->plus ? '+' : f->space ? ' ' : 0;

  if(*d == '-') {
    sign = *d++;
    n--;
  }

  pad = f->width > n + !!sign ? f->width - n - !!sign : 0;
  put_text(o, f->prefix);

  if(!f->left && !f->zero)
    put_pad(o, ' ', pad);

  if(sign)
    buffer_putc(o, sign);

  /* zeros go after the "0x" of %a */
  if(!f->left && f->zero) {
    if((f->conv | 0x20) == 'a') {
      buffer_put(o, d, 2);
      d += 2;
      n -= 2;
    }

    put_pad(o, '0', pad);
  }

  buffer_put(o, d, n);

  if(f->left)
    put_pad(o, ' ', pad);

  put_text(o, f->suffix);
}

static int
num(const char* s, int64* v) {
  size_t n = str_len(s);

  return n && scan_longlong(s, v) == n ? 0 : -1;
}

int
builtin_seq(int argc, char* argv[]) {
  buffer* o = fd_out->w;
  const char *sep = "\n", *format = NULL, *err;
  struct seq_format fmt = {0};
  int64 first = 1, incr = 1, last, i;
  size_t width = 0, m;
  int k = 1, n, pad = 0;
  char buf[FMT_ULONG + 1];

  while(k < argc && argv[k][0] == '-' && argv[k][1] && (argv[k][1] < '0' || argv[k][1] > '9')) {
    if(!str_diff(argv[k], "--")) {
      k++;
      break;
    }

    if(!str_diff(argv[k], "-w"))
      pad = 1;
    else if(argv[k][1] == 's' || argv[k][1] == 'f') {
      char opt = argv[k][1];
      const char* arg;

      if(argv[k][2])
        arg = argv[k] + 2;
      else if(++k < argc)
        arg = argv[k];
      else
        return builtin_errmsg(argv, argv[k - 1], "option requires an argument");

      if(opt == 's')
        sep = arg;
      else
        format = arg;
    } else
      return builtin_errmsg(argv, argv[k], "invalid option");

    k++;
  }

  if(format) {
    if(pad)
      return builtin_errmsg(argv, "-f", "can't be used with -w");

    if((err = parse_format(format, &fmt)))
      return builtin_errmsg(argv, format, err);
  }

  if((n = argc - k) < 1)
    return builtin_errmsg(argv, "operand", "missing");

  if(n > 3)
    return builtin_errmsg(argv, argv[k + 3], "extra operand");

  if(num(argv[k + n - 1], &last) || (n > 1 && num(argv[k], &first)) || (n > 2 && num(argv[k + 1], &incr)))
    return builtin_errmsg(argv, argv[k], "invalid integer argument");

  if(!incr)
    return builtin_errmsg(argv, argv[k + 1], "zero increment");

  if(pad) {
    width = fmt_longlong(buf, first);

    if((m = fmt_longlong(buf, last)) > width)
      width = m;
  }

  for(i = first; incr > 0 ? i <= last : i >= last; i += incr) {
    uint64 span = incr > 0 ? (uint64)last - (uint64)i : (uint64)i - (uint64)last;

    if(i != first)
      buffer_puts(o, sep);

    if(format)
      put_fmt(o, i, &fmt);
    else
      put_num(o, i, width);

    if(span < (incr > 0 ? (uint64)incr : -(uint64)incr))
      break;
  }

  if(incr > 0 ? first <= last : first >= last)
    buffer_putc(o, '\n');

  buffer_flush(o);
  return 0;
}

#endif /* BUILTIN_SEQ */
