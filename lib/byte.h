/* this header file comes from libowfat, http://www.fefe.de/libowfat/ */
#ifndef BYTE_H
#define BYTE_H

/* for size_t: */
#include "typedefs.h"

#if !defined(_MSC_VER) && !defined(__MSYS__) && !defined(__CYGWIN__) && !defined(__BORLANDC__)
#include <stdint.h>
#endif

#ifndef __pure__
#define __pure__
#endif

/* byte_vercmp compares two version strings in the order of GNU sort -V */
int byte_vercmp(const char* a, size_t an, const char* b, size_t bn) __pure__;

/* all the byte_* functions that would also be implementable by
   string.h functions we only compile & link in when linking
   dynamically (to use the highly optimized/vectorized libc). */
#if LINK_STATIC

/* byte_chr returns the smallest integer i between 0 and len-1
 * inclusive such that one[i] equals needle, or len if not found. */
size_t byte_chr(const void* haystack, size_t len, char needle) __pure__;

/* returns the index of the first byte from the end that is needle */
size_t byte_rchr(const void* haystack, size_t len, char needle) __pure__;

/* byte_copy copies in[0] to out[0], in[1] to out[1], ... and in[len-1]
 * to out[len-1]. */
void byte_copy(void* out, size_t len, const void* in);

/* byte_copyr copies in[len-1] to out[len-1], in[len-2] to out[len-2],
 * ... and in[0] to out[0] */
void byte_copyr(void* out, size_t len, const void* in);

/* byte_diff returns negative, 0, or positive, depending on whether the
 * string a[0], a[1], ..., a[len-1] is lexicographically smaller
 * than, equal to, or greater than the string b[0], b[1], ...,
 * b[len-1]. When the strings are different, byte_diff does not read
 * bytes past the first difference. */
int byte_diff(const void* a, size_t len, const void* b) __pure__;

/* byte_zero sets the bytes out[0], out[1], ..., out[len-1] to 0 */
void byte_zero(void* out, size_t len);

/* byte_fill sets the bytes out[0], out[1], ..., out[len-1] to c */
void byte_fill(void* out, size_t len, int c);

/* byte_ccopy copies in[0] to out[0], n[1] to out[1], ....
   until character c is encountered, returns number of bytes
   copied, including the character c. */
size_t byte_ccopy(void* out, size_t len, const void* in, char c);

/* byte_findb returns the index of the first occurrence of what[0..wlen) in
 * haystack[0..hlen), or hlen if not found. */
size_t byte_findb(const void* haystack, size_t hlen, const void* what, size_t wlen);

/* in case we're linking dynamically, implement functions inline
   by means of libc string.h functions */
#else
#include <string.h>

static inline size_t
byte_chr(const void* in, size_t len, char c) {
  const char* s;

  if((s = memchr(in, c, len)))
    return s - (const char*)in;

  return len;
}

#ifdef HAVE_MEMRCHR
static inline size_t
byte_rchr(const void* haystack, size_t len, char needle) {
  const char* s;

  if((s = memrchr(haystack, needle, len)))
    return s - (const char*)haystack;

  return len;
}
#else
size_t byte_rchr(const void* haystack, size_t len, char needle) __pure__;
#endif

#ifdef HAVE_MEMMEM
static inline size_t
byte_findb(const void* haystack, size_t hlen, const void* what, size_t wlen) {
  const char* b;

  if((b = memmem(haystack, hlen, what, wlen)))
    return b - (const char*)haystack;

  return hlen;
}
#else
size_t byte_findb(const void* haystack, size_t hlen, const void* what, size_t wlen);
#endif

#ifdef HAVE_MEMCCPY
static inline size_t
byte_ccopy(void* out, size_t len, const void* in, char c) {
  char* s;

  if((s = memccpy(out, in, c, len)))
    return s - (char*)out;

  return len;
}
#else
size_t byte_ccopy(void* out, size_t len, const void* in, char c);
#endif

#define byte_copy(out, len, in) memcpy((out), (in), (len))
#define byte_copyr(out, len, in) memmove((out), (in), (len))
#define byte_diff(a, len, b) memcmp((a), (b), (len))
#define byte_zero(out, len) memset((out), '\0', (len))
#define byte_fill(out, len, c) memset((out), (c), (len))

#endif

/* byte_skip returns the length of the run of c at the start of p[0..n), byte_rskip at its end;
 * byte_skipn/byte_rskipn the length of the run of bytes other than c. The scan_charset*skip
 * counterparts for a single byte; byte_skipn is byte_chr. */
size_t byte_skip(const void* p, size_t n, char c) __pure__;
size_t byte_rskip(const void* p, size_t n, char c) __pure__;
size_t byte_rskipn(const void* p, size_t n, char c) __pure__;
#define byte_skipn(p, n, c) byte_chr((p), (n), (c))

/* convenience shortcut to test for equality */
#define byte_equal(a, len, b) (!byte_diff((a), (len), (b)))

/* trim-left */
const char* byte_triml(const char* x, size_t* n, const char* trimchars, unsigned int trimcharslen);

/* read only trim-right */
size_t byte_trimr(const char* x, size_t n, const char* trimchars, unsigned int trimcharslen);

/* replace all occurences of character before with character after */
void byte_replace(char* x, size_t n, char before, char after);

/* ASCII case folding, in place, over out[0..len) */
void byte_lower(void* out, size_t len);
void byte_upper(void* out, size_t len);

#endif