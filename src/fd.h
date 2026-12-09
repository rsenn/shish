#ifndef FD_H
#define FD_H

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "../lib/buffer.h"
#include "../lib/shell.h"
#include "../lib/stralloc.h"
#include "../lib/windoze.h"
#include "../lib/alloc.h"

#include <fcntl.h>

#ifdef HAVE_ALLOCA_H
#include <alloca.h>
#endif

#ifdef __TINYC__
#if WINDOWS_NATIVE
#define NO_OLDNAMES
#define pid_t _pid_t
#define dev_t _dev_t
#endif
#endif
#include <sys/types.h>
#undef NO_OLDNAMES

#include "filter.h"

#ifdef FD_SETSIZE
#define FD_MAX FD_SETSIZE
#else
#define FD_MAX 1024
#endif

#define FD_BUFSIZE 1024
#define FD_BUFSIZE2 (FD_BUFSIZE >> 1)

#ifndef O_LARGEFILE
#define O_LARGEFILE 0
#endif

#ifndef STDSRC_FILENO
#define STDSRC_FILENO -1
#endif
#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#endif
#ifndef STDOUT_FILENO
#define STDOUT_FILENO 1
#endif
#ifndef STDERR_FILENO
#define STDERR_FILENO 2
#endif

#define FD_ISRD(fd) ((fd)->mode & FD_READ)
#define FD_ISWR(fd) ((fd)->mode & FD_WRITE)

#define FD_SIZE (sizeof(struct fd))

struct fd {
  int n;            /* virtual fd */
  int e;            /* effective fd */
  int mode;         /* FD_ modes */
  const char* name; /* name string */

  struct fd* next;
  struct fd** link;
  struct fd* parent;
  struct fd** pos;
  struct fd* dup;        /* this fd is a duplicate of ->dup */
  struct fdstack* stack; /* stack level */

  dev_t dev; /* device for terminal recognition */
  int fl;    /* posix fcntl() mode */

  buffer rb;
  buffer wb;
  buffer* r; /* pointer to effective read buffer */
  buffer* w; /* pointer to effective write buffer */
};

#define fd_ok(e) ((e) >= 0 && (e) < FD_MAX)
#define fd_new(fd, mode) fdtable_newfd((fd), (sh->fdstack), (mode))

/* fd mode */
enum fd_mode {
  FD_READ = 0x0001,
  FD_WRITE = 0x0002,
  FD_APPEND = 0x0004,
  FD_EXCL = 0x0008,
  FD_TRUNC = 0x0010,

  /* types */

  FD_TYPE = 0x0017ff00, /* widened to include FD_FILTER, below */
  FD_FILE = 0x0100,     /* a file that has been opened */
  FD_DIR = 0x0200,
  FD_LINK = 0x0400,
  FD_CHAR = 0x0800,
  FD_BLOCK = 0x1000,
  FD_SOCKET = 0x2000,
  FD_PIPE = 0x4000,       /* a pipe */
  FD_STRALLOC = 0x8000,   /* a stralloc */
  FD_STRING = 0x00010000, /* a nul-terminated string */
  FD_DUP = 0x00020000,    /* a clone of another file descriptor */
  FD_TERM = 0x00040000,   /* is a terminal */
  FD_NULL = 0x00080000,   /* explicitly closed (">&-"/"<&-"), see fd_null() */
  FD_FILTER = 0x00100000, /* backed by a chained filter_ops instead of a real fd, see fd_filter() */

  /* todo mode */

  FD_FLUSH = 0x01000000,    /* flush the buffer */
  FD_CLOSE = 0x02000000,    /* close the buffer */
  FD_FREENAME = 0x04000000, /* free the name */
  FD_DUPNAME = 0x08000000,  /* copy the name */
  FD_FREE = 0x10000000,     /* free the fd struct */
  FD_TMPBUF = 0x40000000,   /* buf alloca */
  FD_OPEN = 0x80000000
};

enum {
  FD_SUBST = (FD_STRALLOC | FD_WRITE),
  FD_HERE = (FD_STRALLOC | FD_READ),

  FD_READWRITE = (FD_READ | FD_WRITE),
  FD_DEFFILE = (FD_FILE | FD_CLOSE),
  FD_READFILE = (FD_DEFFILE | FD_READ),
  FD_WRITEFLUSH = (FD_FLUSH | FD_WRITE),
  FD_WRITEFILE = (FD_DEFFILE | FD_WRITEFLUSH),
  FD_RWFILE = (FD_READFILE | FD_WRITEFILE),
};

#define fd_foreach(i) \
  for(i = fd_lo; i < fd_hi; i++) \
    if(fd_list[i])

/* snapshot of the real-kernel-fd bookkeeping globals above (fd_list[]
 * and friends), for scopes that share a process (no fork()) but still
 * need their fd-table effects undone on exit -- see fd_state_save().
 */
struct fd_note {
  struct fd_note* next;
  struct fd* fd;
  int e, rfd, wfd;
  buffer *r, *w;
};

struct fd_state {
  int expected, top, lo, hi;
  unsigned level;        /* fdstack level the scope runs on */
  struct fd_state* prev; /* enclosing scope */
  struct fd_note* notes; /* original state of fds owned outside the scope */
  struct fd* list[FD_MAX];
};

extern struct fd* fd_list[FD_MAX];
extern int fd_expected, fd_top, fd_lo, fd_hi;
extern struct fd_state* fd_scope; /* innermost non-forking scope, or NULL */
extern int fd_write_errno;

<<<<<<< HEAD
=======
#define fd_write_failed() (fd_write_errno != 0)

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
void fd_scope_note(struct fd*);

int fd_dup(struct fd*, int dfd);
int fd_error(int n, const char* msg);
int fd_getname(struct fd*);
int fd_mmap(struct fd*, const char* fname);
int fd_needbuf(struct fd*);
int fd_null(struct fd*);
int fd_pipe(struct fd*);
int fd_setfd(struct fd*, int e);
int fd_stat(struct fd*);
int fd_tempfile(struct fd*);
struct fd* fd_push(struct fd*, int n, int mode);
struct fd* fd_reinit(struct fd*, int mode);
void fd_allocbuf(struct fd*, size_t n);
void fd_close(struct fd*);
void fd_dump(struct fd*, buffer* b);
void fd_dumplist(buffer* b);
void fd_filter(struct fd*, const struct filter_ops* ops, void* ctx);
ssize_t fd_write(int fd, void* buf, size_t len, void* arg);
void buffer_filter_init(buffer*, const struct filter_ops* ops, void* ctx);
void fd_free(struct fd*);
void fd_here(struct fd*, stralloc* sa);
void fd_init(struct fd*, int n, int mode);
void fd_open(struct fd*, const char* fname, long mode);
void fd_pop(struct fd*);
void fd_print(struct fd*, buffer* b);
void fd_setbuf(struct fd*, void* buf, size_t n);
void fd_state_restore(struct fd_state*);
void fd_state_save(struct fd_state*);
void fd_string(struct fd*, const char* s, size_t len);
void fd_subst(struct fd*, stralloc* sa);

#define fd_malloc() ((struct fd*)alloc(FD_SIZE))
#define fd_mallocb() ((struct fd*)alloc(FD_SIZE + FD_BUFSIZE))
#define fd_alloca() ((struct fd*)alloca(FD_SIZE))
#define fd_allocab() ((struct fd*)alloca(FD_SIZE + FD_BUFSIZE))

#ifdef HAVE_ALLOCA
#define fd_alloc fd_alloca
#define fd_allocb fd_allocab
#else
#define fd_alloc fd_malloc
#define fd_allocb fd_mallocb
#endif

/* allocate an fd (fd_push_allocb: with a FD_BUFSIZE buffer behind it) and push it as fd n.
 * Macros, not functions: alloca() memory must live in the caller's frame. On the heap the
 * fd frees itself (FD_FREE) when popped.
 *
 *   struct fd* o = fd_push_allocb(STDOUT_FILENO, FD_WRITE);
 * ----------------------------------------------------------------------- */
#ifdef HAVE_ALLOCA
#define fd_push_alloc(n, mode) fd_push(fd_alloca(), (n), (mode))
#define fd_push_allocb(n, mode) fd_push(fd_allocab(), (n), (mode))
#else
#define fd_push_alloc(n, mode) fd_push(fd_malloc(), (n), (mode) | FD_FREE)
#define fd_push_allocb(n, mode) fd_push(fd_mallocb(), (n), (mode) | FD_FREE)
#endif

/* an fd for redir_eval() to push: alloca'd, or NULL when there is no alloca
 * (redir_eval() then mallocs a persistent one itself) */
#ifdef HAVE_ALLOCA
#define fd_alloc_or_null() fd_alloc()
#else
#define fd_alloc_or_null() ((struct fd*)NULL)
#endif

#endif /* FD_H */
