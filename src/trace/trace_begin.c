#include "../trace.h"

#ifdef ENABLE_TRACE
#include "../eval.h"
#include "../sh.h"
#include "../program.h"
#include "../../lib/byte.h"
#include "../../lib/fmt.h"
#include "../../lib/str.h"
#include "../../lib/windoze.h"
#include <errno.h>
#include <stdlib.h>

#if WINDOWS_NATIVE
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#endif

#define TRACE_LINE 8192
#define TRACE_FD_MIN 200

static const char* const trace_names[TRACE_NMODULES] = {
    "exec",
    "builtin",
    "fd",
    "fdstack",
    "fdtable",
    "eval",
    "expand",
    "redir",
    "var",
    "sh",
    "job",
    "sig",
    "parse",
};

static char trace_buf[TRACE_LINE];
static size_t trace_len;
static const char *trace_tail, *trace_module_name;
static int trace_first, trace_saved_errno, trace_out = -2, trace_init_done, trace_time;
static unsigned int trace_mask;

/* "exec,fd,-job" -> bit mask; "all" selects everything */
static void
trace_parse(const char* s) {
  while(*s) {
    size_t n = 0, i;
    int neg = 0;

    while(*s == ',')
      s++;

    if(*s == '-') {
      neg = 1;
      s++;
    }

    while(s[n] && s[n] != ',')
      n++;

    if(n == 3 && !str_diffn(s, "all", 3)) {
      trace_mask = neg ? 0 : ~0u;
    } else {
      for(i = 0; i < TRACE_NMODULES; i++)
        if(str_len(trace_names[i]) == n && !str_diffn(s, trace_names[i], n)) {
          if(neg)
            trace_mask &= ~(1u << i);
          else
            trace_mask |= 1u << i;
        }
    }

    s += n;
  }
}

static void
trace_setup(void) {
  const char *sel = getenv(PROGRAM_ENV "_TRACE"), *file = getenv(PROGRAM_ENV "_TRACE_FILE");

  trace_init_done = 1;

  if(!sel || !*sel)
    return;

  trace_parse(sel);

  {
    const char* t = getenv(PROGRAM_ENV "_TRACE_TIME");

    trace_time = t && *t && str_diff(t, "0");
  }

  if(file && !str_diff(file, "-")) {
    trace_out = 2;
  } else {
    int fd = open(file && *file ? file : "trace.log", O_WRONLY | O_CREAT | O_APPEND, 0644);

#if !WINDOWS_NATIVE
    /* move it out of the way of the descriptors the shell hands out,
       and don't leak it into exec'd programs */
    if(fd >= 0) {
      int hi = fcntl(fd, F_DUPFD_CLOEXEC, TRACE_FD_MIN);

      if(hi >= 0) {
        close(fd);
        fd = hi;
      }
    }
#endif
    trace_out = fd;
  }
}

/* " t=SEC.USEC", monotonic and absolute, so that all processes of a tree share it */
static void
trace_stamp(void) {
  unsigned long sec, usec;
  char num[32];

#if WINDOWS_NATIVE
  ULONGLONG ms = GetTickCount64();

  sec = (unsigned long)(ms / 1000);
  usec = (unsigned long)(ms % 1000) * 1000;
#else
  struct timespec ts;

  if(clock_gettime(CLOCK_MONOTONIC, &ts))
    return;

  sec = (unsigned long)ts.tv_sec;
  usec = (unsigned long)(ts.tv_nsec / 1000);
#endif

  trace_put(" t=", 3);
  trace_put(num, fmt_ulong(num, sec));
  trace_put(".", 1);
  trace_put(num, fmt_ulong0(num, usec, 6));
}

int
trace_begin(enum trace_module mod, const char* event, const char* open, const char* close) {
  char num[32];
  size_t n;

  trace_saved_errno = errno;

  if(!trace_init_done)
    trace_setup();

  if(trace_out < 0 || !(trace_mask & (1u << mod)))
    return 0;

  trace_len = 0;
  trace_first = 1;
  trace_tail = close;
  trace_module_name = trace_names[mod];

  trace_put("[", 1);
#if WINDOWS_NATIVE
  n = fmt_ulong(num, (unsigned long)sh_pid);
#else
  n = fmt_ulong(num, (unsigned long)getpid());
#endif
  trace_put(num, n);
  trace_put(":", 1);
  n = fmt_ulong(num, eval_depth());
  trace_put(num, n);
  if(trace_time)
    trace_stamp();
  trace_put("] ", 2);
  trace_put(trace_module_name, str_len(trace_module_name));
  trace_put(".", 1);
  trace_put(event, str_len(event));
  trace_put(open, str_len(open));
  trace_first = 1;
  return 1;
}

void
trace_end(void) {
  trace_put(trace_tail, str_len(trace_tail));

  if(trace_len < TRACE_LINE)
    trace_buf[trace_len++] = '\n';
  else
    trace_buf[TRACE_LINE - 1] = '\n';

  {
    ssize_t r = write(trace_out, trace_buf, trace_len);
    (void)r;
  }

  errno = trace_saved_errno;
}

/* used by trace_value.c: append text to the line being built */
void
trace_put(const char* s, size_t n) {
  if(trace_len + n >= TRACE_LINE - 4) {
    if(trace_len < TRACE_LINE - 4) {
      size_t room = TRACE_LINE - 4 - trace_len;
      byte_copy(trace_buf + trace_len, room, s);
      trace_len += room;
    }
    /* ellipsis, at most once */
    if(trace_len < TRACE_LINE - 1 && trace_buf[trace_len - 1] != '~')
      trace_buf[trace_len++] = '~';
    return;
  }

  byte_copy(trace_buf + trace_len, n, s);
  trace_len += n;
}

/* separator + key= before a value; NULL key writes the bare value */
void
trace_key(const char* key) {
  if(!trace_first)
    trace_put(", ", 2);

  trace_first = 0;

  if(key) {
    trace_put(key, str_len(key));
    trace_put("=", 1);
  }
}

void
trace_open(const char* key, const char* bracket) {
  trace_key(key);
  trace_put(bracket, 1);
  trace_first = 1;
}

void
trace_close(const char* bracket) {
  trace_put(bracket, 1);
  trace_first = 0;
}

/* is `fd` the descriptor the trace itself writes to? */
int
trace_is_fd(int fd) {
  return fd == trace_out;
}
#endif /* ENABLE_TRACE */
