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
#include <setjmp.h>
#include <stddef.h>

#include "../../lib/stralloc.h"

/* internals shared by the shutil_*.c exports (BUILD_SHUTIL_WASM).
 * Every export starts with shutil_begin(), wraps its parse in
 * setjmp(shutil_syntax_error) and leaves the source with source_popfd().
 * ----------------------------------------------------------------------- */

/* target of a syntax error: parse_error() longjmps here via parse_exit_hook */
extern jmp_buf shutil_syntax_error;

/* one-time shell setup, then forget the last error */
void shutil_begin(void);

/* fd table setup, once; then parse_exit_hook = shutil_exit_hook */
void shutil_fd_init(void);

/* parse_exit_hook target: records the error, then longjmps to shutil_syntax_error */
void shutil_exit_hook(int code);

/* the last error, JSON text; len 0 = none */
extern stralloc shutil_err;

/* record {"message":msg[0..len),"line":line,"column":column} in shutil_err */
void shutil_fail_at(const char* msg, size_t len, unsigned line, unsigned column);

extern int sh_no_position;

/* the _n exports: src[0..len) of shell text, embedded NULs kept */
char* shutil_format_n(const char* src, size_t len);
char* shutil_parse_ast_n(const char* src, size_t len, int loc_mode);
char* shutil_check_n(const char* src, size_t len, const char* policy, size_t policy_len);


#endif
#endif
