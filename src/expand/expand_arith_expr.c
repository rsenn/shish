#include "../expand.h"
#include "../trace.h"
#include "../../lib/scan.h"
#include "../tree.h"
#include "../../lib/uint64.h"
#include <assert.h>

size_t
scan_number(const char* x, int64* n, unsigned* base) {
  const char* p = x;

  if(base)
    *base = 10;

  if(*p == '0') {
    if(base)
      *base = 8;

    p++;

    if(*p == 'x' || *p == 'X') {
      if(base)
        *base = 16;
      return scan_xlonglong(p + 1, (uint64*)n);
    }

    return scan_8longlong(p, (uint64*)n);
  }

  return scan_longlong(p, n);
}

/* read all of t[0..n) as one number, "-" or "+" first: 1 on success, 0 if anything is left or
 * there is no digit. "012" is octal and "0x1f" hex, as in a literal.
 * "08", "09" are invalid (octal digits only 0-7).
 * ----------------------------------------------------------------------- */
static int
scan_whole(const char* t, size_t n, int64* r) {
  int neg = n && *t == '-';
  size_t skip = neg || (n && *t == '+'), prefix = 0, k;

  t += skip;
  n -= skip;

  if(n && *t == '0') {
    if(n > 1 && (t[1] == 'x' || t[1] == 'X'))
      prefix = 2;
    else if(n > 1 && (t[1] == '8' || t[1] == '9'))
      return 0;
    else
      prefix = 1;
  }

  k = scan_number(t, r, 0);

  if(n == 0 || k + prefix != n || (k == 0 && prefix != 1))
    return 0;

  if(neg)
    *r = -*r;

  return 1;
}

/* expand an arithmetic expression
 * ----------------------------------------------------------------------- */
int
expand_arith_expr(union node* expr, int64* r) {
  int ret = 0;

  *r = 0;

  /* "$((--))": an operand is missing */
  if(!expr)
    return 1;

  switch(expr->id) {
    case N_ARGARITH: /* "$((...))" inside an expression */
    case N_ARGCMD: {
      stralloc sa;
      stralloc_init(&sa);
      expand_tosa(expr, &sa);
      stralloc_nul(&sa);

      scan_number(sa.s, r, 0);

      stralloc_free(&sa);
      break;
    }

    /* a number glued to a substitution: "0$v" */
    case N_ARG: {
      stralloc sa;
      stralloc_init(&sa);
      expand_tosa(expr, &sa);
      stralloc_nul(&sa);
      ret = !scan_whole(sa.s, sa.len, r);

      if(ret)
        *r = 0;

      stralloc_free(&sa);
      break;
    }

    case A_PAREN: {
      union node* n = ((struct narithunary*)expr)->node;
      int64 v = 0;

      while(n) {
        ret = expand_arith_expr(n, &v);
        if(ret)
          break;
        n = n->next;
      }
      *r = v;
      break;
    }

    case A_TERNARY: ret = expand_arith_ternary(&expr->narithternary, r); break;

    case A_UNARYMINUS:
    case A_UNARYPLUS:
    case A_NOT:
    case A_BNOT:
    case A_PREINCR:
    case A_PREDECR:
    case A_POSTINCR:
    case A_POSTDECR: ret = expand_arith_unary(&expr->narithunary, r); break;

    case A_OR:
    case A_AND:
    case A_BITOR:
    case A_BITXOR:
    case A_BITAND:
    case A_EQ:
    case A_NE:
    case A_LT:
    case A_GT:
    case A_GE:
    case A_LE:
    case A_SHL:
    case A_SHR:
    case A_ADD:
    case A_SUB:
    case A_MUL:
    case A_DIV:
    case A_MOD:
    case A_EXP: ret = expand_arith_binary(&expr->narithbinary, r); break;

    case A_NUM:
      *r = ((struct narithnum*)expr)->num;
      ret = 0;
      break;

    case N_ARGPARAM: {
      stralloc value;
      wordlist wl;

      stralloc_init(&value);
      wordlist_init_str(&wl, &value);
      expand_param(&expr->nargparam, &wl, 0);
      wordlist_close(&wl);

      /* blanks around the number do not matter */
      char* t = value.s;
      size_t n = value.len;

      while(n && (t[n - 1] == ' ' || t[n - 1] == '\t' || t[n - 1] == '\n'))
        t[--n] = '\0';

      while(n && (*t == ' ' || *t == '\t' || *t == '\n')) {
        t++;
        n--;
      }

      /* POSIX: an unset or empty variable is 0 in arithmetic context,
         not a parse failure. */
      if(n == 0) {
        *r = 0;
        ret = 0;
      } else {
        /* a leading 0 is octal, 0x hex, as in a literal ("n=012; $((n))" is 10) */
        ret = !scan_whole(t, n, r);

        if(ret)
          *r = 0;
      }

      stralloc_free(&value);
      break;
    }

    case A_VASSIGN:
    case A_VADD:
    case A_VSUB:
    case A_VMUL:
    case A_VDIV:
    case A_VMOD:
    case A_VSHL:
    case A_VSHR:
    case A_VBITAND:
    case A_VBITXOR:
    case A_VBITOR: ret = expand_arith_assign(&expr->narithbinary, r); break;

    default:
      TRACE(TRACE_EXPAND, "arith.unsupported", trace_kind("kind", expr->id));
      ret = -1;
      break;
  }

  return ret;
}
