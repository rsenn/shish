/* this header file comes from libowfat,  http://www.fefe.de/libowfat/ */
#ifndef BUFFER_H
#define BUFFER_H

#include <stdarg.h>

#include "typedefs.h"
#include "uint64.h"

typedef ssize_t(buffer_op_sys)(int fd, void* buf, size_t len);
typedef ssize_t(buffer_op_proto)(int fd, void* buf, size_t len, void* arg);
typedef ssize_t(buffer_op_fn)(/*int fd, void* buf, size_t len, void* arg*/);
typedef buffer_op_fn* buffer_op_ptr;

struct buffer;

typedef struct buffer {
  char* x;                        /* actual buffer space */
  size_t p;                       /* current position */
  size_t n;                       /* current size of string in buffer */
  size_t a;                       /* allocated buffer size */
  buffer_op_proto* op;            /* use read(2) or write(2) */
  void* cookie;                   /* used internally by the to-stralloc buffers,  and for buffer
                                     chaini(ng */
  void (*deinit)(struct buffer*); /* called to munmap/free cleanup,  with a
                              pointer to the buffer as argument */
  fd_t fd;                        /* passed as first argument to op */
} buffer;

#define BUFFER_INIT(op, fd, buf, len) {(buf), 0, 0, (len), (buffer_op_proto*)(void*)(op), NULL, NULL, (fd)}
#define BUFFER_INIT_FREE(op, fd, buf, len) {(buf), 0, 0, (len), (buffer_op_proto*)(void*)(op), NULL, buffer_free, (fd)}
#define BUFFER_INIT_READ(op, fd, buf, len) BUFFER_INIT(op, fd, buf, len) /*obsolete*/
#define BUFFER_INSIZE 65535
#define BUFFER_OUTSIZE 32768

#define BUFFER_INIT_SA(sa) {0, 0, 0, 0, (buffer_op_proto*)&stralloc_write, (void*)(sa), NULL, (uintptr_t)(sa)}
#define BUFFER_INIT_SA3(sa, buf, len) {(buf), 0, 0, (len), (buffer_op_proto*)&stralloc_write, (void*)(sa), NULL, (uintptr_t)(sa)}
#define BUFFER_FROM_SA(sa) BUFFER_INIT_SA3(sa, alloca(BUFFER_OUTSIZE), BUFFER_OUTSIZE)

/* Return backing storage pointer of b. */
static inline char*
buffer_PTR(const buffer* b) {
  return b->x;
}

/* Return total backing capacity of b. */
static inline size_t
buffer_SIZE(const buffer* b) {
  return b->n;
}

/* Return start pointer of b's backing buffer. */
static inline char*
buffer_BEGIN(const buffer* b) {
  return b->x;
}

/* Return one-past-end pointer of b's backing buffer. */
static inline char*
buffer_END(const buffer* b) {
  return b->x + b->n;
}

/* Return the larger of b's bound a and size n. */
static inline size_t
buffer_CAPACITY(const buffer* b) {
  return b->a > b->n ? b->a : b->n;
}

/* Return pointer to b's current cursor position. */
static inline char*
buffer_PEEK(const buffer* b) {
  return b->x + b->p;
}

/* Return pointer at byte offset pos past b's cursor. */
static inline char*
buffer_SKIP(const buffer* b, size_t pos) {
  return b->x + b->p + pos;
}

/* Return remaining bytes from b's cursor to end. */
static inline size_t
buffer_LEN(const buffer* b) {
  return b->n - b->p;
}

/* Return remaining bytes after offset pos from b's cursor. */
static inline size_t
buffer_LEFT(const buffer* b, size_t pos) {
  return (b->n - b->p) - pos;
}

/* Return whether ptr lies inside b's backing range. */
static inline int
buffer_WITHIN(const buffer* b, const char* ptr) {
  return ptr >= buffer_BEGIN(b) && ptr < buffer_END(b);
}

/* Return remaining headroom from b's cursor to capacity. */
static inline size_t
buffer_HEADROOM(const buffer* b) {
  return buffer_CAPACITY(b) - b->p;
}

/* Expand to [begin, end) backing-buffer pointers for b */
#define buffer_RANGE(b) buffer_BEGIN(b), buffer_END(b)

/* Expand to [begin + pos, end) backing-buffer pointers for b */
#define buffer_SPAN(b, pos) (buffer_BEGIN(b) + (pos)), buffer_END(b)

/* Expand to (peek, len) cursor slice pair for b */
#define buffer_PAIR(b) buffer_PEEK(b), buffer_LEN(b)

/* Expand to (skip, left) cursor slice pair at offset pos */
#define buffer_WINDOW(b, pos) buffer_SKIP((b), (pos)), buffer_LEFT((b), (pos))

/* Advance cursor p by len bytes (statement macro; b and len evaluated once). */
#define buffer_SEEK(b, len) \
  do { \
    buffer* _b = (b); \
    size_t _len = (len); \
    _b->p += _len; \
  } while(0)

/* Advance cursor p by len bytes and ensure high-water mark n covers p.
 * Note: preserves the original clamping behavior (n < p -> n = a), while
 * evaluating b and len once each. */
#define buffer_GROW(b, len) \
  do { \
    buffer* _b = (b); \
    size_t _len = (len); \
    _b->p += _len; \
    if(_b->n < _b->p) \
      _b->n = _b->a; \
  } while(0)

/* buffer_op_proto-conforming wrappers around read(2)/write(2) -- use
 * these instead of casting &read/&write directly, since that cast is
 * across a mismatched signature (buffer_op_sys has 3 args, not 4) and
 * traps under WebAssembly's call_indirect. */
ssize_t buffer_op_read(int fd, void* buf, size_t len, void* arg);
ssize_t buffer_op_write(int fd, void* buf, size_t len, void* arg);

void buffer_init(buffer*, buffer_op_proto*, int fd, char* y, size_t ylen);
void buffer_free(buffer* buf);
void buffer_munmap(buffer* buf);
int buffer_mmapread(buffer*, const char* filename);
int buffer_mmapread_fd(buffer*, int fd);
void buffer_close(buffer* b);

/* reading from an fd... if it is a regular file,  then  buffer_mmapread_fd is
   called, otherwise  buffer_init(&b,  read,  fd,  malloc(8192),  8192) */

/* Flush buffered output in b to its underlying sink; returns 0 on success
 * or -1 on error (setting errno). */
int buffer_flush(buffer* b);

/* Append len bytes from x to buffer b, flushing as needed; returns 0 on
 * success or -1 on error. */
int buffer_put(buffer*, const char* x, size_t len);

/* Append len bytes from x to buffer b and flush; returns total bytes
 * written/flushed, or -1 on error. */
ssize_t buffer_putflush(buffer*, const char* x, size_t len);

/* Append NUL-terminated string x to buffer b, flushing as needed; returns 0
 * on success or -1 on error. */
int buffer_puts(buffer*, const char* x);

/* Append NUL-terminated string x to buffer b and flush; returns total bytes
 * written/flushed, or -1 on error. */
ssize_t buffer_putsflush(buffer*, const char* x);

#if defined(__GNUC__) && !defined(__LIBOWFAT_INTERNAL) && !defined(__dietlibc__) && !defined(NO_BUILTINS)
/* as a little gcc-specific hack,  if somebody calls buffer_puts with a
 * constant string,  where we know its length at compile-time,  call
 * buffer_put with the known length instead */
#define buffer_puts(b, s) (__builtin_constant_p(s) ? buffer_put(b, s, __builtin_strlen(s)) : buffer_puts(b, s))
#define buffer_putsflush(b, s) (__builtin_constant_p(s) ? buffer_putflush(b, s, __builtin_strlen(s)) : buffer_putsflush(b, s))
#endif

int buffer_putm_internal(buffer* b, ...);

#if defined(__BORLANDC__) || defined(__LCC__)
#else
#endif

/* Write a single ASCII space (' ') to buffer b, flushing if needed;
 * returns 0 on success or -1 on error. */
int buffer_putspace(buffer* b);

/* Write a newline ('\n') to buffer b and flush the buffer;
 * returns bytes written/flushed, or -1 on error. */
ssize_t buffer_putnlflush(buffer* b);

/* Append byte c to buffer s: writes directly into s->x[s->p++] when space
 * remains (s->a != s->p) and returns 0, otherwise falls back to buffer_putc(s, c).
 * Evaluates s and c multiple times; avoid side-effecting expressions. */
#define buffer_PUTC(s, c) (((s)->a != (s)->p) ? ((s)->x[(s)->p++] = (c), 0) : buffer_putc((s), (c)))

/* Refill buffer b when its read cursor b->p reaches b->n via
 * buffer_stubborn_read (if b->op is non-NULL), resetting b->p to 0 and
 * updating b->n to the bytes read. Returns remaining unread bytes (b->n - b->p),
 * 0 when no op/EOF yields 0, or -1 on read error. */
ssize_t buffer_feed(buffer* b);

/* Read a single byte from buffer b into *x, refilling if needed.
 * Returns 1 on success, 0 on EOF, or -1 on read error. */
ssize_t buffer_getc(buffer*, char* x);

/* Read up to len bytes from buffer b into x until any byte in
 * charset[0..setlen) is encountered (stopping before or after the delimiter
 * per implementation). Returns bytes read, 0 on EOF, or -1 on error. */
ssize_t buffer_get_token(buffer*, char* x, size_t len, const char* charset, size_t setlen);

/* Read a line (up to len bytes, including or stopping at '\n' per implementation)
 * from buffer b into x. Returns bytes read, 0 on EOF, or -1 on error. */
ssize_t buffer_getline(buffer*, char* x, size_t len);

/* read bytes until the destination buffer is full (len bytes),  end of
 * file is reached or the read char is in charset (setlen bytes).  An
 * empty line when looking for \n will write '\n' to x and return 0.  If
 * EOF is reached,  \0 is written to the buffer */
int buffer_skip_until(buffer*, const char* charset, size_t setlen);

/* this predicate is given the string as currently read from the buffer
 * and is supposed to return 1 if the token is complete,  0 if not. */
typedef int (*string_predicate)(const char* x, size_t len, void* arg);

/* like buffer_get_token but the token ends when your predicate says so */

int buffer_prefetch(buffer*, size_t n);

int buffer_putulong(buffer*, unsigned long int l);
int buffer_putlong(buffer*, signed long int l);

extern buffer* buffer_1;
extern buffer* buffer_2;

#ifdef STRALLOC_H
/* write stralloc to buffer */
int buffer_putsa(buffer*, const stralloc* sa);

typedef int (*sa_predicate)(stralloc* sa, void*);

/* like buffer_get_token_sa but the token ends when your predicate says so */
int buffer_get_token_sa_pred(buffer*, stralloc* sa, sa_predicate p, void*);
/* same,  but clear sa first */
int buffer_get_new_token_sa_pred(buffer*, stralloc* sa, sa_predicate p, void*);

/* make a buffer from a stralloc.
 * Do not change the stralloc after this! */
void buffer_fromsa(buffer*, const stralloc* sa); /* read from sa */
int buffer_tosa(buffer* b, stralloc* sa);        /* write to sa,  auto-growing it */

#endif

void buffer_default(buffer* b, buffer_op_fn* op);

ssize_t buffer_dummyread_fromstr(int, void*, size_t, void*);
ssize_t buffer_dummyread(int, void*, size_t, void*);
ssize_t buffer_dummyreadmmap(int, void*, size_t, void*);

void buffer_dump(buffer* out, buffer* b);
void buffer_frombuf(buffer* b, const char* x, size_t l);
void buffer_fromstr(buffer* b, char* s, size_t len);
int buffer_get_until(buffer* b, char* x, size_t len, const char* charset, size_t setlen);
int buffer_putc(buffer* b, char c);

int buffer_putnspace(buffer* b, int n);
int buffer_putptr(buffer* b, void* ptr);
int buffer_putlong0(buffer* b, long l, int pad);
int buffer_putulong0(buffer* b, unsigned long l, int pad);

ssize_t buffer_stubborn(buffer_op_proto* op, int fd, const char* buf, size_t len, void* ptr);
ssize_t buffer_stubborn_read(buffer_op_proto* op, int fd, const void* buf, size_t len, void* ptr);

int buffer_truncfile(buffer* b, const char* fn);
int buffer_putnc(buffer*, char c, int ntimes);
int buffer_putns(buffer*, const char*, int ntimes);
int buffer_putspad(buffer*, const char* x, size_t pad);

#ifdef UINT64_H
int buffer_putlonglong(buffer*, int64);
int buffer_putulonglong(buffer*, uint64);
int buffer_putxlonglong0(buffer*, uint64, int pad);
int buffer_putxlonglong(buffer*, uint64);

/* Write SLEB128/ULEB128-encoded integers to a buffer;
 * returns 0 on success or -1 on error. */
int buffer_putsleb128(buffer*, int64);
int buffer_putuleb128(buffer*, uint64);
#endif

/* Read SLEB128/ULEB128-encoded integers from a buffer;
 * returns bytes read (via buffer_scan_n), 0 on EOF, or -1 on error. */
#define buffer_getsleb128(b, out) buffer_scan_n((b), &scan_sleb128n, (out))
#define buffer_getuleb128(b, out) buffer_scan_n((b), &scan_uleb128n, (out))

/* Unbounded scan from buffer b's current cursor using scan_fn(ptr, out),
 * advancing b's cursor by the consumed byte count n and returning n (0 on no
 * match). Note: casts void* scan_fn to a function pointer and dereferences b
 * in buffer_SEEK without a NULL check. */
size_t buffer_scan(buffer* b, void* scan_fn, void* out);

/* Bounded scan from buffer b's current cursor using scan_fn(ptr, remaining, out),
 * advancing b's cursor by the consumed byte count n and returning n (0 on no
 * match). Note: casts void* scan_fn to a function pointer and dereferences b
 * in buffer_SEEK without a NULL check. */
size_t buffer_scan_n(buffer* b, void* scan_fn, void* out);

/* Format and emit val into buffer b using a caller-supplied formatter callback
 * (cast from void* fmt_fn) and payload val, returning the byte count r written
 * or -1 on overflow, allocation failure, or output error:
 *
 *   - putfmt:  two-pass formatting via fn(ptr, val) using a sizing pass
 *              (NULL) to determine scratch space, preferring b's window,
 *              a 64-byte stack buffer, or alloc(); appends via buffer_put
 *              when not already inside b and frees any heap allocation.
 *
 *   - putfmtn: bounded/windowed formatting via fn(ptr, cap, val) using
 *              b's current window when r <= n (advancing via
 *              buffer_SEEK), or retrying into a heap buffer of size r and
 *              appending via buffer_put on overflow.
 *
 *   - putfmtb: explicit-capacity variant using at least cap bytes via
 *              fn(x, val) across b's window, a 64-byte stack buffer, or
 *              alloc(); advances via buffer_SEEK if formatted in place,
 *              otherwise appends via buffer_put and frees heap scratch.
 */
ssize_t buffer_putfmt(buffer* b, void* fmt_fn, intptr_t val);
ssize_t buffer_putfmtn(buffer* b, void* fmt_fn, intptr_t val);
ssize_t buffer_putfmtb(buffer* b, size_t cap, void* fmt_fn, intptr_t val);

#endif
