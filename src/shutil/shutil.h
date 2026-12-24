#ifndef SHUTIL_H
#define SHUTIL_H

/* two builds share these files:
 *   emscripten      shutil.js     (BUILD_SHUTIL_WASM) exports via EMSCRIPTEN_KEEPALIVE
 *   HARNESS_REACTOR shish-reactor (BUILD_HARNESS_REACTOR, WASI) exports via -Wl,--export=NAME */
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#define SHUTIL_EXPORT EMSCRIPTEN_KEEPALIVE
#elif defined(HARNESS_REACTOR)
#define SHUTIL_EXPORT
#endif

#ifdef SHUTIL_EXPORT
#include <stddef.h>

#include "../../lib/stralloc.h"

/* internals shared by the shutil_*.c exports (BUILD_SHUTIL_WASM).
 * Every export starts with shutil_begin() and parses with shutil_parse(),
 * or checks parse_aborted itself.
 * ----------------------------------------------------------------------- */

/* one-time shell setup, then forget the last error */
void shutil_begin(void);

/* fd table setup, once; then parse_exit_hook = shutil_exit_hook */
void shutil_fd_init(void);

/* parse_exit_hook target: records the error */
void shutil_exit_hook(int code);

/* the last error, JSON text; len 0 = none */
extern stralloc shutil_err;

union node;

/* src[0..len) parsed whole into *script; 0 on a syntax error */
int shutil_parse(const char* src, size_t len, union node** script);

/* record {"message":msg[0..len),"line":line,"column":column} in shutil_err */
void shutil_fail_at(const char* msg, size_t len, unsigned line, unsigned column);

/* the _n exports: src[0..len) of shell text, embedded NULs kept */
char* shutil_format_n(const char* src, size_t len);
char* shutil_parse_ast_n(const char* src, size_t len, int loc_mode);
char* shutil_check_n(const char* src, size_t len, const char* policy, size_t policy_len);

#endif
#endif
