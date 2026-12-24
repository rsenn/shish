#include "../history.h"
#include "../prompt.h"
#include "../term.h"
#include "../var.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"
#include "../../lib/scan.h"
#include "../../lib/windoze.h"

#if !WINDOWS_NATIVE
#include <poll.h>
#endif

/* minimal vi editing. insert mode is the normal line editor; ESC enters
 * command mode, where a key is a command read by term_vimode():
 *
 *   [n]h l 0 ^ _ $ g_ | % w b e ge W B E gE f F t T ; ,  motions
 *   [n]d c y <motion>  dd cc yy         operators (cw acts like ce)
 *   d c y i|a w W " ' ` ( [ { <         text objects (diw, ci", da()
 *   [n]x X D C s S r<c> ~ p P           single-key edits
 *   [n]i a I A                          insert mode, the text repeated n times
 *   u U .                               undo (again: redo), restore the line, repeat the change
 *   k j - + [n]G                        history up, down, to entry n
 *   /pat ?pat n N                       search older, newer; repeat, reverse
 *   #                                   comment the line out and enter it
 *   [n]v                                edit the line, or entry n, in $VISUAL and run it
 *
 * $KEYTIMEOUT is how many milliseconds a lone ESC waits for a following key (50).
 * ----------------------------------------------------------------------- */
int term_vi_cmd;

static stralloc vi_yank;
static char vi_fkey, vi_fchar; /* last f/F/t/T and its target, for ; and , */

static stralloc vi_undo, vi_orig;         /* the line before the last change; the line when command mode began */
static unsigned long vi_undo_pos;
static char vi_rec[32], vi_last[32];       /* keys of the running command; of the last change, for "." */
static int vi_nrec, vi_nlast, vi_overflow; /* vi_nlast 0: nothing to repeat */
static const char* vi_rp;                  /* keys "." feeds back */
static int vi_rn, vi_replay;
static int vi_dirty;   /* the running command changed the line */
static int vi_enter;   /* the running command ends the line */
static int vi_nosnap;  /* vi_set() leaves vi_undo alone */
static int vi_undo_ok; /* vi_undo holds this line's earlier state */
static unsigned long vi_icnt, vi_istart;   /* [n]i: repeat count and where the typed text starts */

/* 0 blank, 1 word char, 2 punctuation; with <big> everything non-blank is 1 */
static int
vi_class(char c, int big) {
  if(c == ' ' || c == '\t')
    return 0;

  if(big)
    return 1;

  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ? 1 : 2;
}

static int
vi_getc(char* c) {
  if(vi_rn) {
    *c = *vi_rp++;
    vi_rn--;
    return 1;
  }

  if(buffer_getc(&term_input, c) <= 0)
    return 0;

  if(vi_nrec < (int)sizeof(vi_rec))
    vi_rec[vi_nrec++] = *c;
  else
    vi_overflow = 1;

  return 1;
}

/* replaces the edit line by <n> and puts the cursor at <pos> */
static void
vi_set(stralloc* n, unsigned long pos) {
  if(!vi_nosnap) {
    stralloc_copyb(&vi_undo, term_cmdline.s, term_cmdline.len);
    vi_undo_pos = term_pos;
  }

  vi_dirty = 1;
  vi_undo_ok = 1;
  term_setline(n->s, n->len);

  if(term_vi_cmd && pos >= n->len)
    pos = n->len ? n->len - 1 : 0;

  term_left(n->len - pos);
}

/* applies operator <op> (d, c or y) to the range [a, b) */
static void
vi_apply(char op, unsigned long a, unsigned long b) {
  stralloc n;

  if(b > term_cmdline.len)
    b = term_cmdline.len;

  if(a >= b)
    return;

  stralloc_zero(&vi_yank);
  stralloc_catb(&vi_yank, &term_cmdline.s[a], b - a);

  if(op == 'c')
    term_vi_cmd = 0;

  if(op == 'y') {
    term_left(term_pos - (a < term_pos ? a : term_pos));
    term_right(a > term_pos ? a - term_pos : 0);
    return;
  }

  stralloc_init(&n);
  stralloc_catb(&n, term_cmdline.s, a);
  stralloc_catb(&n, &term_cmdline.s[b], term_cmdline.len - b);
  vi_set(&n, a);
  stralloc_free(&n);
}

/* finds <ch> <cnt> times from <pos> in direction <dir>; -1 if not there */
static long
vi_find(char key, char ch, unsigned long cnt, unsigned long pos) {
  const char* s = term_cmdline.s;
  long len = term_cmdline.len, i = pos, dir = (key == 'f' || key == 't') ? 1 : -1;

  while(cnt--) {
    /* t/T repeated with ';' must not stay stuck on the char next to it */
    i += dir;

    while(i >= 0 && i < len && s[i] != ch)
      i += dir;

    if(i < 0 || i >= len)
      return -1;
  }

  if(key == 't')
    i--;
  else if(key == 'T')
    i++;

  return i;
}

/* target of motion <m> repeated <n> times, or -1; *incl is set when the
 * character under the target belongs to an operator's range */
static long
vi_motion(char m, unsigned long n, int* incl) {
  const char* s = term_cmdline.s;
  long len = term_cmdline.len, p = term_pos;
  char c;
  int big = m == 'W' || m == 'B' || m == 'E';

  *incl = 0;

  switch(m) {
    case 'h': return p - (long)n < 0 ? 0 : p - (long)n;
    case 'l': return p + (long)n > len ? len : p + (long)n;
    case '0': return 0;
    case '^':
    case '_':
      for(p = 0; p < len && vi_class(s[p], 0) == 0; p++)
        ;
      return p;
    case '$': *incl = 1; return len ? len - 1 : 0;
    case 'g':
      if(!vi_getc(&c))
        return -1;

      if(c == '_') {
        /* last non-blank */
        for(p = len; p > 0 && vi_class(s[p - 1], 0) == 0;)
          p--;

        *incl = 1;
        return p ? p - 1 : 0;
      }

      if(c == 'e' || c == 'E') {
        /* end of the previous word */
        big = c == 'E';
        *incl = 1;

        while(n--) {
          for(c = p < len ? vi_class(s[p], big) : 0; p > 0 && vi_class(s[p], big) == c && c;)
            p--;
          while(p > 0 && vi_class(s[p], big) == 0)
            p--;
        }

        return p;
      }

      return -1;
    case '|': return (long)n - 1 >= len ? len - 1 : (long)n - 1;
    case '%': {
      const char* b = "()[]{}";
      long i, d = 1;

      /* the first bracket at or after the cursor, and its partner */
      for(; p < len && !(c = s[p], c && str_chr(b, c) < 6); p++)
        ;

      if(p >= len)
        return -1;

      i = str_chr(b, s[p]);
      *incl = 1;

      for(c = b[i ^ 1]; (i & 1) ? (p > 0) : (p + 1 < len);) {
        p += (i & 1) ? -1 : 1;

        if(s[p] == b[i])
          d++;
        else if(s[p] == c && !--d)
          return p;
      }

      return -1;
    }
    case 'w':
    case 'W':
      while(n--) {
        int k = p < len ? vi_class(s[p], big) : 0;

        while(p < len && k && vi_class(s[p], big) == k)
          p++;
        while(p < len && vi_class(s[p], big) == 0)
          p++;
      }
      return p;
    case 'b':
    case 'B':
      while(n--) {
        if(p > 0)
          p--;
        while(p > 0 && vi_class(s[p], big) == 0)
          p--;
        for(c = vi_class(s[p], big); p > 0 && vi_class(s[p - 1], big) == c;)
          p--;
      }
      return p;
    case 'e':
    case 'E':
      *incl = 1;
      while(n--) {
        if(p + 1 < len)
          p++;
        while(p + 1 < len && vi_class(s[p], big) == 0)
          p++;
        for(c = vi_class(s[p], big); p + 1 < len && vi_class(s[p + 1], big) == c;)
          p++;
      }
      return p;
    case 'f':
    case 'F':
    case 't':
    case 'T':
      if(!vi_getc(&c))
        return -1;
      vi_fkey = m;
      vi_fchar = c;
      *incl = m == 'f' || m == 't';
      return vi_find(m, c, n, p);
    case ';':
    case ',':
      if(!vi_fkey)
        return -1;
      c = vi_fkey;
      if(m == ',')
        c = c == 'f' ? 'F' : c == 'F' ? 'f' : c == 't' ? 'T' : 't';
      *incl = c == 'f' || c == 't';
      return vi_find(c, vi_fchar, n, p);
  }

  return -1;
}

/* reads a decimal count starting at <*c>; returns it (0 = none) */
static unsigned long
vi_count(char* c) {
  unsigned long n = 0;

  while((*c >= '1' && *c <= '9') || (n && *c == '0')) {
    n = n * 10 + (*c - '0');

    if(!vi_getc(c))
      break;
  }

  return n;
}

static void
vi_paste(int after, unsigned long cnt) {
  stralloc n;
  unsigned long at = term_pos + (after && term_cmdline.len ? 1 : 0), i;

  if(!vi_yank.len)
    return;

  stralloc_init(&n);
  stralloc_catb(&n, term_cmdline.s, at);

  for(i = 0; i < cnt; i++)
    stralloc_catb(&n, vi_yank.s, vi_yank.len);

  stralloc_catb(&n, &term_cmdline.s[at], term_cmdline.len - at);
  vi_set(&n, at + cnt * vi_yank.len - 1);
  stralloc_free(&n);
}

/* the line as it is now is what "u" returns to after the insert that starts here */
static void
vi_snap(void) {
  stralloc_copyb(&vi_undo, term_cmdline.s, term_cmdline.len);
  vi_undo_pos = term_pos;
  vi_undo_ok = 1;
}

/* the object <k> (iw, a", ib ...) around the cursor as the range [*a, *b); 0 if there is none */
static int
vi_object(char k, int around, unsigned long* a, unsigned long* b) {
  const char* s = term_cmdline.s;
  long len = term_cmdline.len, p = term_pos, i, j;
  char open = 0, close = 0;

  if(!len)
    return 0;

  switch(k) {
    case 'w':
    case 'W': {
      int big = k == 'W', c = vi_class(s[p], big);

      for(i = p; i > 0 && vi_class(s[i - 1], big) == c;)
        i--;
      for(j = p + 1; j < len && vi_class(s[j], big) == c;)
        j++;

      if(around) {
        /* the blanks after the word, else the blanks before it */
        if(c && j < len && vi_class(s[j], big) == 0)
          while(j < len && vi_class(s[j], big) == 0)
            j++;
        else if(c)
          while(i > 0 && vi_class(s[i - 1], big) == 0)
            i--;
      }

      *a = i;
      *b = j;
      return 1;
    }

    case '"':
    case '\'':
    case '`': {
      long q = -1;

      /* quotes pair up from the line start: the pair holding the cursor, else the next one */
      for(i = 0; i < len; i++) {
        if(s[i] != k)
          continue;

        if(q < 0) {
          q = i;
        } else {
          if(p <= i) {
            *a = q + !around;
            *b = i + !!around;
            return 1;
          }

          q = -1;
        }
      }

      return 0;
    }

    case '(': case ')': case 'b': open = '('; close = ')'; break;
    case '[': case ']': open = '['; close = ']'; break;
    case '{': case '}': case 'B': open = '{'; close = '}'; break;
    case '<': case '>': open = '<'; close = '>'; break;
    default: return 0;
  }

  {
    int d = 0;

    /* back to the unmatched opener (the cursor may sit on it or on the closer) */
    for(i = p; i >= 0; i--) {
      if(s[i] == close && i != p)
        d++;
      else if(s[i] == open && d-- == 0)
        break;
    }

    if(i < 0)
      return 0;

    for(j = i + 1, d = 0; j < len; j++) {
      if(s[j] == open)
        d++;
      else if(s[j] == close && d-- == 0)
        break;
    }

    if(j >= len)
      return 0;

    *a = i + !around;
    *b = j + !!around;
    return 1;
  }
}

/* leaves command mode; the cursor sits on a character, so one back */
static void
vi_command(void) {
  /* "3ix<ESC>": the text typed since the "i" goes in two more times */
  if(vi_icnt > 1 && term_pos > vi_istart) {
    stralloc n;
    unsigned long i, tl = term_pos - vi_istart;

    stralloc_init(&n);
    stralloc_catb(&n, term_cmdline.s, term_pos);

    for(i = 1; i < vi_icnt; i++)
      stralloc_catb(&n, &term_cmdline.s[vi_istart], tl);

    stralloc_catb(&n, &term_cmdline.s[term_pos], term_cmdline.len - term_pos);
    vi_nosnap = 1;
    vi_set(&n, term_pos + (vi_icnt - 1) * tl);
    vi_nosnap = 0;
    stralloc_free(&n);
  }

  vi_icnt = 0;
  stralloc_copyb(&vi_orig, term_cmdline.s, term_cmdline.len);
  term_vi_cmd = 1;
  term_left(1);
}

/* ESC seen. 0 if it starts an arrow-key sequence for term_ansi(), else
 * it was a plain ESC and command mode is entered (a key typed right after
 * it, or none within 50ms, is the first command) */
int
term_vi_escape(void) {
  char c;

#if !WINDOWS_NATIVE
  if(term_input.p == term_input.n) {
    struct pollfd pfd = {term_input.fd, POLLIN, 0};

    const char* kt = var_value("KEYTIMEOUT", NULL);
    unsigned long ms = 50;

    if(kt)
      scan_ulong(kt, &ms);

    if(poll(&pfd, 1, (int)ms) <= 0) {
      vi_command();
      return 1;
    }
  }
#endif

  if(!vi_getc(&c))
    return 0;

  term_input.p--;

  if(c == '[' || c == 'O')
    return 0;

  vi_command();
  return 1;
}

/* one command; <c> is its first key (count or command) */
static void vi_cmd(char c);

static void
vi_cmd(char c) {
  unsigned long n1, n2, cnt;
  unsigned long len = term_cmdline.len, pos = term_pos;
  char op = 0;
  long to;
  int incl;

  n1 = vi_count(&c);

  if(c == 'd' || c == 'c' || c == 'y') {
    op = c;

    if(!vi_getc(&c))
      return;

    n2 = vi_count(&c);
    cnt = (n1 ? n1 : 1) * (n2 ? n2 : 1);

    /* text object: diw, ci", ya( ... */
    if(c == 'i' || c == 'a') {
      unsigned long a, b;
      char k;

      if(vi_getc(&k) && vi_object(k, c == 'a', &a, &b))
        vi_apply(op, a, b);

      return;
    }

    if(c == op) {
      vi_apply(op, 0, len);
      return;
    }

    if(op == 'c' && (c == 'w' || c == 'W') && pos < len && vi_class(term_cmdline.s[pos], 0))
      c = c == 'w' ? 'e' : 'E';

    if((to = vi_motion(c, cnt, &incl)) < 0)
      return;

    if((unsigned long)to < pos)
      vi_apply(op, to, pos);
    else
      vi_apply(op, pos, to + incl);

    return;
  }

  cnt = n1 ? n1 : 1;

  if((to = vi_motion(c, cnt, &incl)) >= 0) {
    if(len && (unsigned long)to >= len)
      to = len - 1;

    if((unsigned long)to < pos)
      term_left(pos - to);
    else
      term_right(to - pos);

    return;
  }

  switch(c) {
    case 'x': vi_apply('d', pos, pos + cnt); break;
    case 'X': vi_apply('d', pos > cnt ? pos - cnt : 0, pos); break;
    case 'D': vi_apply('d', pos, len); break;
    case 'C': vi_apply('c', pos, len); break;
    case 's': vi_apply('c', pos, pos + cnt); break;
    case 'S': vi_apply('c', 0, len); break;
    case 'p': vi_paste(1, cnt); break;
    case 'P': vi_paste(0, cnt); break;
    case 'i':
    case 'a':
    case 'I':
    case 'A':
      vi_snap();
      term_vi_cmd = 0;

      if(c == 'a')
        term_right(1);
      else if(c == 'I')
        term_home();
      else if(c == 'A')
        term_end();

      vi_icnt = cnt;
      vi_istart = term_pos;
      break;
    case '~':
      if(len && pos < len) {
        stralloc n;
        unsigned long i;

        stralloc_init(&n);
        stralloc_copyb(&n, term_cmdline.s, len);

        for(i = pos; i < pos + cnt && i < len; i++) {
          char* ch = &n.s[i];

          if(*ch >= 'a' && *ch <= 'z')
            *ch -= 32;
          else if(*ch >= 'A' && *ch <= 'Z')
            *ch += 32;
        }

        vi_set(&n, pos + cnt);
        stralloc_free(&n);
      }
      break;
    case 'r':
      if(vi_getc(&c) && c >= ' ' && pos + cnt <= len) {
        stralloc n;
        unsigned long i;

        stralloc_init(&n);
        stralloc_copyb(&n, term_cmdline.s, len);

        for(i = 0; i < cnt; i++)
          n.s[pos + i] = c;

        vi_set(&n, pos + cnt - 1);
        stralloc_free(&n);
      }
      break;
    case 'u':
    case 'U':
      if(vi_undo_ok || c == 'U') {
        stralloc n;

        /* "u" swaps with the line before the last change, so a second "u" is the redo */
        stralloc_init(&n);

        if(c == 'u')
          stralloc_copyb(&n, vi_undo.s, vi_undo.len);
        else
          stralloc_copyb(&n, vi_orig.s, vi_orig.len);

        vi_set(&n, c == 'u' ? vi_undo_pos : 0);
        stralloc_free(&n);
        vi_dirty = 0;
      }
      break;
    case '.':
      if(vi_nlast > 0 && !vi_replay) {
        vi_rp = vi_last + 1;
        vi_rn = vi_nlast - 1;
        vi_replay = 1;
        vi_cmd(vi_last[0]);
        vi_replay = vi_rn = 0;
      }
      break;
    case 'k':
    case '-': history_prev(); break;
    case 'j':
    case '+': history_next(); break;
    case '/':
    case '?':
    case 'n':
    case 'N': term_vi_history(c, 0); break;
    case 'G': term_vi_history(c, n1); break;
    case '#': {
      stralloc n;

      stralloc_init(&n);
      stralloc_catb(&n, "#", 1);
      stralloc_catb(&n, term_cmdline.s, len);
      vi_set(&n, 0);
      history_add(n.s, n.len); /* sh_loop() records no line without a command */
      stralloc_free(&n);
      vi_enter = 1;
      vi_dirty = 0; /* "." must not enter the next line */
      break;
    }
#if BUILTIN_FC && BUILTIN_HISTORY
    case 'v':
      /* "fc" edits the newest entry, so the line goes into the history first; an empty
         line leaves the previous command there. Not at PS2: the line is half a command. */
      if(prompt_number == 1) {
        stralloc n;

        stralloc_init(&n);
        stralloc_cats(&n, "fc -e \"${VISUAL:-${EDITOR:-vi}}\"");

        if(n1) {
          stralloc_catc(&n, ' ');
          stralloc_catulong0(&n, n1, 0);
        } else {
          history_add(term_cmdline.s, len);
        }

        vi_set(&n, 0);
        stralloc_free(&n);
        vi_enter = 1;
        vi_dirty = 0;
      }
      break;
#endif
  }
}

/* a new line is being read: nothing to undo yet */
void
term_vi_reset(void) {
  vi_undo_ok = 0;
}

int
term_vimode(char c) {
  vi_dirty = vi_enter = 0;
  vi_icnt = 0;

  if(!vi_replay) {
    vi_rec[0] = c;
    vi_nrec = 1;
    vi_overflow = 0;
  }

  vi_cmd(c);

  /* a change that leaves the editor in command mode is what "." repeats */
  if(vi_dirty && term_vi_cmd && !vi_overflow && !vi_replay && vi_rec[0] != '.') {
    byte_copy(vi_last, (size_t)vi_nrec, vi_rec);
    vi_nlast = vi_nrec;
  }

  return vi_enter;
}
