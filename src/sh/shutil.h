#ifndef SHUTIL_H
#define SHUTIL_H

/* two builds share these files:
 *   emscripten      shutil.js     (BUILD_SHUTIL_WASM) exports via EMSCRIPTEN_KEEPALIVE
 *   PHALANX_REACTOR shish-reactor (BUILD_PHALANX_REACTOR, WASI) exports via -Wl,--export=NAME */
#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#define SHUTIL_EXPORT EMSCRIPTEN_KEEPALIVE
#elif defined(PHALANX_REACTOR)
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


/* the reactor's own state: one-time shell init (variables, functions and cwd live on after it) */
#ifdef PHALANX_REACTOR
void phalanx_begin(void);

/* phalanx_run() results beyond a shell exit status (0..255) */
enum {
  PHALANX_SYNTAX = 256,   /* syntax error, nothing ran; details in shutil_error() */
  PHALANX_REJECTED = 257, /* "mode reject" and the gate blocked something, nothing ran */
  PHALANX_POLICY = 258    /* policy this build cannot enforce, nothing ran */
};

enum { PHALANX_NEUTRALISE = 0, PHALANX_REJECT = 1, PHALANX_UNSUPPORTED = -1 };

int phalanx_mode(const char* p, size_t n);
#endif

#endif
#endif
