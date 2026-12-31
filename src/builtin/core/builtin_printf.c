#include "builtin_config.h"

#if BUILTIN_PRINTF

#include "../../../lib/stralloc.h"
#include "../../builtin.h"
#include "../../fdtable.h"
#include "../../../lib/buffer.h"
#include "../../../lib/fmt.h"
#include "../../../lib/scan.h"
#include "../../../lib/str.h"
#include "../../../lib/uint64.h"
#include "../../../lib/alloc.h"
#include <errno.h>
#include <math.h>   /* fabs */
#include <stdlib.h> /* strtod, strtoll, strtoull */

/* expand a single backslash escape starting at p[0] (the '\\').
 * writes the resulting char to *out, returns the number of source
 * bytes consumed (including the leading backslash). If the sequence
 * is `\c`, sets *stop = 1 and returns the consumed count.
 *
 *   bmode  0: format string, `\ddd` takes 1-3 octal digits
 *          1: %b operand,   `\0ddd` takes a 0 and 0-3 more; `\ddd` as above */
static unsigned
printf_esc(const char* p, char* out, int* stop, int bmode) {
  unsigned char ch = 0;
  unsigned n;

  switch(p[1]) {
    case 'a': *out = '\a'; return 2;
    case 'b': *out = '\b'; return 2;
    case 'f': *out = '\f'; return 2;
    case 'n': *out = '\n'; return 2;
    case 'r': *out = '\r'; return 2;
    case 't': *out = '\t'; return 2;
    case 'v': *out = '\v'; return 2;
    case '\\': *out = '\\'; return 2;
    case '"': *out = '"'; return 2;
    case '/': *out = '/'; return 2;
    case 'c': *stop = 1; return 2;
    case 'x':
      n = scan_xchar(&p[2], &ch);
      if(n == 0) {
        *out = '\\';
        return 1;
      }
      *out = (char)ch;
      return 2 + n;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7': {
      unsigned int v = 0, k = 0, start = (bmode && p[1] == '0') ? 2 : 1;

      while(k < 3 && p[start + k] >= '0' && p[start + k] <= '7')
        v = v * 8 + (unsigned)(p[start + k++] - '0');

      *out = (char)(v & 0xff);
      return start + k;
    }
    case '\0': *out = '\\'; return 1;
    default:
      /* unknown escape: copy backslash verbatim */
      *out = '\\';
      return 1;
  }
}

/* emit format-literal text up to the next '%' or end. Returns position
 * advanced past the literal. Sets *stop if `\c` is encountered. */
static const char*
printf_emit_literal(const char* fmt, int* stop) {
  char buf[1];

  while(*fmt && *fmt != '%') {
    if(*fmt == '\\') {
      unsigned n = printf_esc(fmt, buf, stop, 0);

      if(*stop)
        return fmt + n;

      buffer_put(fd_out->w, buf, 1);
      fmt += n;
    } else {
      buffer_put(fd_out->w, fmt, 1);
      fmt++;
    }
  }

  return fmt;
}

/* unescape an argument that is the target of %b (same rules as for the
 * format string itself, including \c which stops output) */
static void
printf_emit_bstring(const char* s, int* stop) {
  char buf[1];

  while(*s) {
    if(*s == '\\') {
      unsigned n = printf_esc(s, buf, stop, 1);

      if(*stop)
        return;

      buffer_put(fd_out->w, buf, 1);
      s += n;
    } else {
      buffer_put(fd_out->w, s, 1);
      s++;
    }
  }
}

/* take next arg, treat empty as 0/empty per the spec */
static const char*
printf_arg(int argc, char* argv[], int* idx) {
  if(*idx >= argc)
    return "";

  return argv[(*idx)++];
}

/* status of the whole run: 1 once any numeric operand was not a number */
static int printf_status;

/* check where a C-constant conversion stopped: nothing converted or trailing text is "invalid
 * number" (status 1, the valid prefix is still used); a range error only warns (value saturated) */
static void
printf_check(char* argv[], const char* s, const char* end, int range) {
  if(range)
    builtin_errmsg(argv, (char*)s, "Numerical result out of range");
  else if(end == s ? *s != '\0' : *end != '\0') {
    builtin_errmsg(argv, (char*)s, "invalid number");
    printf_status = 1;
  }
}

/* signed operand: 0x1f, 010, +5, -5, 'c (code of c) */
static int64
printf_arg_long(int argc, char* argv[], int* idx) {
  const char* s = printf_arg(argc, argv, idx);
  char* end;
  long long v;

  if(s[0] == '\'' || s[0] == '"')
    /* per POSIX: a leading single or double quote means the value
       is the numeric value of the character that follows */
    return (int64)(unsigned char)s[1];

  errno = 0;
  v = strtoll(s, &end, 0);
  printf_check(argv, s, end, errno == ERANGE);
  return (int64)v;
}

/* unsigned operand: as above; a negative number wraps (-1 is 18446744073709551615) */
static uint64
printf_arg_ulong(int argc, char* argv[], int* idx) {
  const char* s = printf_arg(argc, argv, idx);
  char* end;
  unsigned long long v;

  if(s[0] == '\'' || s[0] == '"')
    return (uint64)(unsigned char)s[1];

  errno = 0;
  v = strtoull(s, &end, 0);
  printf_check(argv, s, end, errno == ERANGE);
  return (uint64)v;
}

/* floating-point argument: a leading quote is the code of the next character, else strtod() */
static double
printf_arg_double(int argc, char* argv[], int* idx) {
  const char* s = printf_arg(argc, argv, idx);
  char* end;
  double v;

  if(s[0] == '\'' || s[0] == '"')
    return (double)(unsigned char)s[1];

  v = strtod(s, &end);
  printf_check(argv, s, end, 0);

  /* musl's strtod drops the sign of "-nan" */
  return v != v && s[0] == '-' ? -fabs(v) : v;
}

/* a parsed "%[flags][width][.precision]" directive, minus the final
 * conversion character */
typedef struct {
  int left, zero, plus, space, alt;
  int width; /* -1 if unspecified */
  int prec;  /* -1 if unspecified */
  int argnum; /* 1-based argument number, 0 if not numbered */
} printf_spec;

static const char*
printf_parse_flags(const char* f, printf_spec* sp) {
  for(;;) {
    switch(*f) {
      case '-': sp->left = 1; break;
      case '0': sp->zero = 1; break;
      case '+': sp->plus = 1; break;
      case ' ': sp->space = 1; break;
      case '#': sp->alt = 1; break;
      default: return f;
    }

    f++;
  }
}

/* parse a "%[flags][width][.precision]" spec starting right after the
 * '%'; a '*' width/precision consumes the next printf argument. Returns
 * a pointer to the conversion character. */
static const char*
printf_parse_spec(const char* f, printf_spec* sp, int argc, char* argv[], int* idx) {
  sp->left = sp->zero = sp->plus = sp->space = sp->alt = 0;
  sp->width = -1;
  sp->prec = -1;
  sp->argnum = 0;

  /* step 1: before flags, check for numbered argument "%n$" */
  if(*f >= '0' && *f <= '9') {
    unsigned int n = 0;
    const char* p = f;

    p += scan_uint(p, &n);
    if(n > 0 && *p == '$') {
      sp->argnum = (int)n;
      f = p + 1; /* skip digits and '$' */
    }
  }

  f = printf_parse_flags(f, sp);

  if(*f == '*') {
    int64 w;

    if((w = printf_arg_long(argc, argv, idx)) < 0) {
      sp->left = 1;
      w = -w;
    }

    sp->width = (int)w;
    f++;
  } else if(*f >= '0' && *f <= '9') {
    unsigned int w = 0;

    f += scan_uint(f, &w);
    sp->width = (int)w;
  }

  if(*f == '.') {
    f++;

    if(*f == '*') {
      int64 p = printf_arg_long(argc, argv, idx);

      sp->prec = p < 0 ? -1 : (int)p;
      f++;
    } else {
      unsigned int p = 0;

      f += scan_uint(f, &p);
      sp->prec = (int)p;
    }
  }

  return f;
}

/* emit a (sign)(prefix)(zero-padding to precision)(digits) numeric
 * conversion, applying width/flag padding around it */
static void
printf_emit_numeric(
    const printf_spec* sp, char sign, const char* prefix, const char* digits, size_t dlen) {
  size_t plen = prefix ? str_len(prefix) : 0;
  size_t prec_pad = 0, body, width, pad;
  int zero_pad;

  if(sp->prec == 0 && dlen == 1 && digits[0] == '0')
    dlen = 0;
  else if(sp->prec > (int)dlen)
    prec_pad = (size_t)sp->prec - dlen;

  body = (sign ? 1u : 0u) + plen + prec_pad + dlen;
  width = sp->width > 0 ? (size_t)sp->width : 0;
  pad = width > body ? width - body : 0;

  zero_pad = sp->zero && !sp->left && sp->prec < 0;

  if(!sp->left && !zero_pad)
    while(pad--)
      buffer_put(fd_out->w, " ", 1);

  if(sign)
    buffer_put(fd_out->w, &sign, 1);
  if(plen)
    buffer_put(fd_out->w, prefix, plen);

  if(!sp->left && zero_pad)
    while(pad--)
      buffer_put(fd_out->w, "0", 1);

  while(prec_pad--)
    buffer_put(fd_out->w, "0", 1);

  if(dlen)
    buffer_put(fd_out->w, digits, dlen);

  if(sp->left)
    while(pad--)
      buffer_put(fd_out->w, " ", 1);
}

/* printf built-in
 * ----------------------------------------------------------------------- */
const char help_printf[] = "    Format and print arguments.\n"
                           "\n"
                           "    format          a printf-style format string, with %s %b %c %d %i\n"
                           "                    %u %o %x %X %e %E %f %F %g %G %a %A %% conversions and\n"
                           "                    \\ escapes; reused\n"
                           "                    repeatedly if there are more args than directives\n"
                           "    args            values consumed by the format's conversions\n";

int
builtin_printf(int argc, char* argv[]) {
  const char* fmt;
  int idx, did_arg, stop = 0;
  char numbuf[FMT_8LONG + 1];

  int first = (argc > 1 && str_equal(argv[1], "--")) ? 2 : 1;

  printf_status = 0;

  if(argc <= first) {
    builtin_errmsg(argv, "printf", "usage: printf format [args...]");
    return 1;
  }

  fmt = argv[first];
  idx = first + 1;

  int base = 0;       /* accumulated offset for numbered arguments */
  int highest_argnum = 0;

  do {
    const char* f = fmt;
    did_arg = 0;
    int pass_highest = 0; /* highest argnum in this pass */

    while(*f && !stop) {
      f = printf_emit_literal(f, &stop);

      if(stop || !*f)
        break;

      /* *f == '%' */

      f++;

      if(*f == '%') {
        buffer_put(fd_out->w, "%", 1);
        f++;
        continue;
      }

      {
        const char* spec_start = f;
        printf_spec sp;
        f = printf_parse_spec(f, &sp, argc, argv, &idx);

        /* step 2: if this conversion uses a numbered argument, point idx at it */
        int save_idx = idx;
        if(sp.argnum > 0) {
          idx = first + base + sp.argnum;
          if(sp.argnum > pass_highest)
            pass_highest = sp.argnum;
        }

        switch(*f) {
          case 's': {
            const char* s = printf_arg(argc, argv, &idx);
            size_t width, pad, slen = str_len(s);

            if(sp.prec >= 0 && (size_t)sp.prec < slen)
              slen = (size_t)sp.prec;

            width = sp.width > 0 ? (size_t)sp.width : 0;
            pad = width > slen ? width - slen : 0;

            if(!sp.left)
              while(pad--)
                buffer_put(fd_out->w, " ", 1);

            if(slen)
              buffer_put(fd_out->w, s, slen);

            if(sp.left)
              while(pad--)
                buffer_put(fd_out->w, " ", 1);

            did_arg = 1;
            break;
          }
          case 'b': {
            const char* s = printf_arg(argc, argv, &idx);

            printf_emit_bstring(s, &stop);
            did_arg = 1;
            break;
          }
          case 'c': {
            const char* s = printf_arg(argc, argv, &idx);
            size_t clen = s[0] ? 1 : 0;
            size_t width = sp.width > 0 ? (size_t)sp.width : 0;
            size_t pad = width > clen ? width - clen : 0;

            if(!sp.left)
              while(pad--)
                buffer_put(fd_out->w, " ", 1);

            if(clen)
              buffer_put(fd_out->w, s, 1);

            if(sp.left)
              while(pad--)
                buffer_put(fd_out->w, " ", 1);

            did_arg = 1;
            break;
          }
          case 'd':
          case 'i': {
            int64 v = printf_arg_long(argc, argv, &idx);
            uint64 uv;
            char sign = 0;
            size_t n;

            if(v < 0) {
              sign = '-';
              uv = (uint64)(-(v + 1)) + 1;
            } else {
              uv = (uint64)v;

              if(sp.plus)
                sign = '+';
              else if(sp.space)
                sign = ' ';
            }

            n = fmt_ulonglong(numbuf, uv);
            printf_emit_numeric(&sp, sign, NULL, numbuf, n);
            did_arg = 1;
            break;
          }
          case 'u': {
            uint64 v = printf_arg_ulong(argc, argv, &idx);
            size_t n = fmt_ulonglong(numbuf, v);

            printf_emit_numeric(&sp, 0, NULL, numbuf, n);
            did_arg = 1;
            break;
          }
          case 'o': {
            uint64 v = printf_arg_ulong(argc, argv, &idx);
            size_t n = fmt_8longlong(numbuf, v);

            if(sp.alt && (n == 0 || numbuf[0] != '0') && sp.prec <= (int)n)
              sp.prec = (int)n + 1;

            printf_emit_numeric(&sp, 0, NULL, numbuf, n);
            did_arg = 1;
            break;
          }
          case 'x':
          case 'X': {
            uint64 v = printf_arg_ulong(argc, argv, &idx);
            size_t n = fmt_xlonglong(numbuf, v);
            const char* prefix = NULL;

            if(*f == 'X') {
              size_t i;

              for(i = 0; i < n; i++)
                if(numbuf[i] >= 'a' && numbuf[i] <= 'f')
                  numbuf[i] = (char)(numbuf[i] - ('a' - 'A'));
            }

            if(sp.alt && v != 0)
              prefix = (*f == 'X') ? "0X" : "0x";

            printf_emit_numeric(&sp, 0, prefix, numbuf, n);
            did_arg = 1;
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
            double v = printf_arg_double(argc, argv, &idx);
            char buf[128], conv = *f, sign = 0;
            const char* body = buf;
            char* big = NULL;
            printf_spec fp = sp;
            size_t n;

            n = fmt_f64(buf, sizeof(buf), v, sp.prec, (char)(conv | (sp.alt ? 0x80 : 0)));

            if(n >= sizeof(buf)) {
              big = alloc(n + 1);
              fmt_f64(big, n + 1, v, sp.prec, (char)(conv | (sp.alt ? 0x80 : 0)));
              body = big;
            }

            if(body[0] == '-') {
              sign = '-';
              body++;
              n--;
            } else if(sp.plus)
              sign = '+';
            else if(sp.space)
              sign = ' ';

            /* precision is already applied; inf/nan are never zero-padded */
            fp.prec = -1;
            if((body[0] | 0x20) == 'i' || (body[0] | 0x20) == 'n')
              fp.zero = 0;

            printf_emit_numeric(&fp, sign, NULL, body, n);

            if(big)
              alloc_free(big);
            did_arg = 1;
            break;
          }
          default:
            /* unknown directive: emit the original "%..." text as a
               fallback, rather than aborting --- configure scripts
               sometimes pass through user-provided format strings */
            buffer_put(fd_out->w, "%", 1);
            buffer_put(fd_out->w, spec_start, (size_t)(f - spec_start));

            if(*f)
              buffer_put(fd_out->w, f, 1);

            break;
        }
        /* step 2 (cont): if this conversion used a numbered argument, restore idx */
        if(sp.argnum > 0)
          idx = save_idx;
      }

      if(*f)
        f++;
    }
    /* if numbered arguments were used in this pass, advance base by the highest argnum */
    if(pass_highest > 0)
      base += pass_highest;
    /* if there are still args left and the format used at least one
       arg this round, repeat the format -- POSIX behavior. */
  } while(!stop && did_arg && (base > 0 ? (first + 1 + base < argc) : (idx < argc)));

  buffer_flush(fd_out->w);
  return printf_status;
}

/* printf as a chained producer: run on the first step() with fd_out->w pointed at a string,
 * the whole output is one unit
 * ----------------------------------------------------------------------- */
struct printf_filter {
  struct filter_in in;
  stralloc out;
  int argc, ret;
  unsigned done : 1;
};

static int
printf_setup(void* ctx) {
  struct printf_filter* p = ctx;

  while(p->in.errargv[p->argc])
    p->argc++;

  return 0;
}

static int
printf_step(void* ctx, const char** unit, size_t* len) {
  struct printf_filter* p = ctx;
  buffer b, *saved = fd_out->w;

  if(p->done)
    return 0;

  p->done = 1;
  buffer_tosa(&b, &p->out);
  fd_out->w = &b;
  p->ret = builtin_printf(p->argc, p->in.errargv);
  fd_out->w = saved;
  *unit = p->out.s;
  *len = p->out.len;
  return 1;
}

static int
printf_filter_status(void* ctx) {
  return ((struct printf_filter*)ctx)->ret;
}

static void
printf_finish(void* ctx) {
  stralloc_free(&((struct printf_filter*)ctx)->out);
}

const struct filter_ops printf_ops = {
    .size = sizeof(struct printf_filter),
    .setup = printf_setup,
    .step = printf_step,
    .status = printf_filter_status,
    .finish = printf_finish,
};
const struct builtin_filter printf_filter = {&printf_ops};
#endif /* BUILTIN_PRINTF */
