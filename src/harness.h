#ifndef HARNESS_H
#define HARNESS_H

#include "exec.h"
#include "tree.h"
#include "../lib/buffer.h"
#include "../lib/stralloc.h"
#include "../lib/windoze.h"

/* "--harness" needs a unix socket and a process of its own */
#if defined(AST_HARNESS) && !WINDOWS_NATIVE && !defined(__wasi__) && !defined(__EMSCRIPTEN__)
#define HARNESS_MODE 1
#endif

/* AST meta-harness (BUILD_AST_HARNESS): parse, byte-range splice, format
 * and the "--ast-harness -c SCRIPT" mode built on them
 * ----------------------------------------------------------------------- */

/* one byte-range edit: bytes [start, end) of the script become text */
struct sh_edit {
  size_t start;
  size_t end;
  const char* text;
  size_t len;
};

/* parse the current source to EOF; every top-level list is appended to one chain.
 * NULL for an empty script (a syntax error leaves through parse_exit_hook). */
union node* sh_parse(void);

/* apply edits to s[0..n) and append the result to out.
 *
 *   stralloc*              out  receives the new text
 *   const char*            s    the original script
 *   size_t                 n    its length in bytes
 *   const struct sh_edit*  e    edits, sorted by start, not overlapping
 *   size_t                 ne   number of edits
 *
 * returns 0, or -1 (out untouched) when an edit is unsorted, overlapping or past n
 * ----------------------------------------------------------------------- */
int sh_splice(stralloc* out, const char* s, size_t n, const struct sh_edit* e, size_t ne);

/* canonical text of a tree, appended to out */
void sh_format(union node* list, stralloc* out);

/* default security visitor: walk list, neutralise every command it refuses
 * (the command becomes ":"), append "command\0reason\0" per command to reasons.
 * returns the number of commands blocked. */
int harness_scan(union node* list, stralloc* reasons);

/* the verdict as one minified JSON object written to b: {"harness":"confirm",...} when reasons
 * is not empty, {"harness":"ok","ast":[..]} when it is. text is sh_format() of list. */
void harness_json(buffer* b, union node* list, const stralloc* reasons, const stralloc* text);

/* the whole mode: parse, scan, print the confirm line, wait for y/n, run.
 * sets sh->exitcode; the caller exits with it. */
void harness_run(void);

/* the AI harness interface (BUILD_HARNESS_REACTOR): one-time shell init (variables, functions and cwd live on after it) */
#ifdef HARNESS_REACTOR
#include <stddef.h>

void harness_begin(void);

/* harness_eval() results beyond a shell exit status (0..255) */
enum {
  HARNESS_SYNTAX = 256,   /* syntax error, nothing ran; details in shutil_error() */
  HARNESS_REJECTED = 257, /* "mode reject" and the gate blocked something, nothing ran */
  HARNESS_POLICY = 258    /* policy this build cannot enforce, nothing ran */
};

enum { HARNESS_NEUTRALISE = 0, HARNESS_REJECT = 1, HARNESS_UNSUPPORTED = -1 };

int harness_mode(const char* p, size_t n);
#endif

/* harness mode: "shish --harness SETUP [--control SOCKET]", see doc/ast-harness.md
 * ----------------------------------------------------------------------- */
#ifdef HARNESS_MODE
#define HARNESS_HOOK "command_resolve"

/* out of the way of the descriptors a script uses */
#define HARNESS_FD 200

extern int harness_listen_fd;  /* the non-blocking socket, -1 without --control */
extern int harness_control_fd; /* the connection being served, else -1 */
extern pid_t harness_owner;    /* the shell that made the socket */
extern int harness_pass;       /* the next exec_command() goes past the hook */

/* runs setup, whose functions only the harness sees; control: socket path or NULL */
void harness_setup(const char* setup, const char* control);

/* shows the harness's functions (inside = 1) or the script's; returns the old value */
int harness_swap(int inside);

/* the hook is defined and not running */
int harness_hooked(void);

/* runs a command through the hook, then what its $REPLY names */
int harness_dispatch(int argc, char** argv, enum execflag flag);

/* binds and listens on path, non-blocking; the socket is removed when the shell exits */
void harness_listen(const char* path);

/* accepts a waiting controller and serves it (the shell stands still) until its empty
   message or its disconnect; no one waiting: returns at once */
void harness_poll(void);

/* the prompt runs only some builtins (and the functions it defined): see harness_allowed.c */
extern int harness_restricted;
struct command;
int harness_allowed(const struct command* cmd, char** argv);
int harness_refuse(char** argv); /* says so on stderr, returns 126 */

/* the IO trap's events wait for the next prompt: harness_event() queues one, harness_event_take() hands them over */
void harness_event(const char* path, const char* mode, int deny);
const char* harness_event_take(size_t* len);

/* one message: 0 done, -1 refused or failed (nothing ran after a syntax error) */
int harness_apply(const char* s, size_t len);
#endif

#endif /* HARNESS_H */
