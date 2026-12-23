#ifndef STRVIEW_H
#define STRVIEW_H

#include <stddef.h>

/* non-owning view of len bytes at str: the holder must not realloc or free
 * str. Same first two members as stralloc, so a stralloc's s/len can be
 * read through one (checked where a union relies on it, e.g. src/tree.h). */
typedef struct strview_s {
  const char* str;
  size_t len;
} strview;

/* Return pointer/length accessors for a strview* v (evaluates arguments as
 * macros; avoid side-effecting expressions).
 *   strview_BEGIN   - start pointer as (const void*)
 *   strview_END     - one-past-end pointer as (const void*)
 *   strview_SIZE    - total length (v->len)
 *   strview_PAIR    - expands to (begin, size) for (const void*, size_t) APIs
 *   strview_RANGE   - expands to (begin, end) half-open pointer range */
#define strview_BEGIN(v) (const void*)(v)->str
#define strview_END(v) (const void*)((v)->str + strview_SIZE(v))
#define strview_SIZE(v) (v)->len
#define strview_PAIR(v) strview_BEGIN(v), strview_SIZE(v)
#define strview_RANGE(v) strview_BEGIN(v), strview_END(v)

/* Return offset-relative accessors for a strview* v starting at byte offset pos
 * (no bounds checking; evaluates v and pos more than once).
 *   strview_PEEK    - pointer to (v->str + pos) as (const char*)
 *   strview_LEN     - remaining byte count (v->len - pos)
 *   strview_PAIR_AT - expands to (peek, len) for bounded slice APIs */
#define strview_PEEK(v, pos) ((v)->str + (pos))
#define strview_LEN(v, pos) ((v)->len - (pos))
#define strview_PAIR_AT(v, pos) strview_PEEK(v, pos), strview_LEN(v, pos)

/* Return a sub-view of src covering the half-open index range [start, end).
 * Negative values count backward from src's length, and start/end are clamped
 * to [0, len] with end >= start. */
strview strview_slice(const strview* src, int start, int end);

/* Return a sub-view of src starting at off (negative values count from the end,
 * clamped to [0, len]). Note: len is interpreted as an end index relative to
 * src's length when negative (or offset by off when non-negative) and clamped
 * to [0, len - off], not a raw byte count. */
strview strview_substring(const strview* src, int off, int len);

/* Return a sub-view of src with leading and trailing bytes in charset[0..charsetlen)
 * removed. Does not copy or allocate; the returned view borrows src's storage. */
strview strview_trim(const strview*, const char* charset, unsigned int charsetlen);

/* Scan a value from view v at *pos using scan_fn(ptr, out), advancing *pos by
 * the consumed byte count n; returns positive on match or 0 if scan_fn returns 0.
 * Note: casts void* scan_fn to size_t (*)(const char*, void*) and assumes
 * *pos is within bounds when v and pos are non-NULL. */
size_t strview_scan(const strview* v, size_t* pos, void* scan_fn, void* out);

/* Bounded variant of strview_scan that invokes scan_fn(ptr, remaining, out)
 * with the remaining byte count from *pos; advances *pos by n and returns positive
 * on match or 0 if scan_fn returns 0. */
size_t strview_scann(const strview* v, size_t* pos, void* scan_fn, void* out);

/* Decode a ULEB128 or SLEB128 integer from view v at cursor pointer *pos into out
 * advancing *pos by the bytes consumed; returns bytes read or 0 on error. */
#define strview_uleb128(v, pos, out) strview_scann((v), (pos), &scan_uleb128n, (out))
#define strview_sleb128(v, pos, out) strview_scann((v), (pos), &scan_sleb128n, (out))

#endif
