/* this header file comes from libowfat, http://www.fefe.de / libowfat/ */
#ifndef FMT_H
#define FMT_H

#include "typedefs.h"
#include "uint32.h"
#include "uint64.h"

#define FMT_LONG 41        /* enough space to hold -2^127 in decimal, plus \0 */
#define FMT_ULONG 40       /* enough space to hold 2^128 - 1 in decimal, plus \0 */
#define FMT_8LONG 44       /* enough space to hold 2^128 - 1 in octal, plus \0 */
#define FMT_XLONG 33       /* enough space to hold 2^128 - 1 in hexadecimal, plus \0 */
#define FMT_LEN ((char*)0) /* convenient abbreviation */

#define FMT_ISO8601 63
/* The formatting routines do not append \0!
 * Use them like this: buf[fmt_ulong(buf, number)] = 0; */

/* convert signed src integer -23 to ASCII '-','2','3', return length.
 * If dest is not NULL, write result to dest */
size_t fmt_long(char* dest, signed long src);

/* convert unsigned src integer 23 to ASCII '2','3', return length.
 * If dest is not NULL, write result to dest */
size_t fmt_ulong(char* dest, unsigned long src);

/* convert unsigned src integer 0x23 to ASCII '2','3', return length.
 * If dest is not NULL, write result to dest */

/* convert unsigned src integer 023 to ASCII '2','3', return length.
 * If dest is not NULL, write result to dest */
size_t fmt_8long(char* dest, unsigned long src);

/* Like fmt_ulong, but prepend '0' while length is smaller than padto.
 * Does not truncate! */
size_t fmt_ulong0(char*, unsigned long src, size_t padto);

/* write '-' for negative integers */
size_t fmt_minus(char* dest, int src);

/* write a human readable ASCII representation of a long integer */
size_t fmt_human(char*, uint64);

/* write a 64-bit float */
size_t fmt_f64(char* dest, size_t cap, double d, int prec, char mode);

#define FMT_ULEB128 10 /* max encoded length of a uint64 (ceil(64 / 7)) */
#define FMT_SLEB128 10 /* max encoded length of a int64 (ceil(64 / 7)) */

/* encode src as ULEB128 or SLEB128; write to dest if non-NULL.
   returns the number of bytes that were (or would be) written. */
size_t fmt_uleb128(char* dest, uint64 src);
size_t fmt_sleb128(char* dest, int64 src);

/* Bounded variants: never write past dest[n) when dest != NULL.
   Returns the full encoded length that would be written (so caller can
   detect truncation/overflow via ret > n). */
size_t fmt_uleb128n(char* dest, size_t len, uint64 src);
size_t fmt_sleb128n(char* dest, size_t len, int64 src);

#ifdef UINT64_H
size_t fmt_8longlong(char* dest, uint64 i);
size_t fmt_ulonglong(char* dest, uint64 i);
size_t fmt_longlong(char* dest, int64 i);
size_t fmt_xlonglong(char* dest, uint64 x);
#endif

#ifdef UINT32_H
size_t fmt_escapecharc(char* dest, uint32 ch);
#endif

#endif
