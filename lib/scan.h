/* this header file comes from libowfat, http://www.fefe.de / libowfat/ */
#ifndef SCAN_H
#define SCAN_H

/* for size_t: */
#include "typedefs.h"

#ifndef __pure__
#define __pure__
#endif

/* interpret src as ASCII decimal number, write number to dest and
 * return the number of bytes that were parsed */
size_t scan_ulong(const char* src, unsigned long* dest);
size_t scan_ulongn(const char* src, size_t n, unsigned long int* dest);

/* interpret src as ASCII octal number, write number to dest and
 * return the number of bytes that were parsed */
size_t scan_8long(const char* src, unsigned long* dest);

#ifdef UINT64_H
size_t scan_longlong(const char* src, int64* dest);
size_t scan_ulonglong(const char* src, uint64* dest);
size_t scan_xlonglong(const char* src, uint64* dest);
#endif

size_t scan_uint(const char* src, unsigned int* dest);
size_t scan_8int(const char* src, unsigned int* dest);
size_t scan_int(const char* src, signed int* dest);

size_t scan_8short(const char* src, unsigned short* dest);

/* return the highest integer n <= limit so that in[i] is element of
 * charset (ASCIIZ string) for all 0 <= i <= n */
size_t scan_charsetnskip(const char* in, const char* charset, size_t limit) __pure__;

/* return the highest integer n <= limit so that in[i] is not element of
 * charset (ASCIIZ string) for all 0 <= i <= n */
size_t scan_noncharsetnskip(const char* in, const char* charset, size_t limit) __pure__;

/* return the highest integer n <= limit so that s[limit - 1 - i] is element
 * of charset (ASCIIZ string) for all 0 <= i <= n */
size_t scan_charsetnrskip(const char* s, const char* charset, size_t limit) __pure__;

/* return the highest integer n <= limit so that s[limit - 1 - i] is not
 * element of charset (ASCIIZ string) for all 0 <= i <= n */
size_t scan_noncharsetnrskip(const char* s, const char* charset, size_t limit) __pure__;

size_t scan_nonwhitenskip(const char*, size_t limit);
size_t scan_whitenskip(const char*, size_t limit);

/* convert from hex ASCII, return 0 to 15 for success or -1 for failure */
int scan_fromhex(unsigned char c);

size_t scan_8longn(const char* src, size_t n, unsigned long* dest);

/* ULEB128/SLEB128 is at most 10 bytes for the full uint64 range. */
#define SCAN_ULEB128_MAX 10
#define SCAN_SLEB128_MAX 10

#ifdef UINT64_H
/* decode a ULEB128 or SLEB128 value from src into *dest.
   returns bytes consumed, or 0 on truncated/overflow input.
   dest may be NULL to skip storing. */
size_t scan_uleb128(const char* src, uint64* dest);
size_t scan_sleb128(const char* src, int64* dest);

/* same, but bounded: never reads past src[n).
   returns bytes consumed, or 0 if no complete value fits in n bytes. */
size_t scan_sleb128n(const char* src, size_t len, int64* dest);
size_t scan_uleb128n(const char* src, size_t len, uint64* dest);

size_t scan_8longlong(const char* src, uint64* dest);
size_t scan_8longlongn(const char* src, size_t len, uint64* dest);
#endif

size_t scan_xchar(const char* src, unsigned char* dest);

/* decode backslash escapes, returns the length written to dst */
size_t scan_unescape(const char* src, size_t len, char* dst, int* stop);

#endif
