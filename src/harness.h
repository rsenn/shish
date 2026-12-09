#ifndef HARNESS_H
#define HARNESS_H

#include "tree.h"
#include "../lib/buffer.h"
#include "../lib/stralloc.h"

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
int sh_harness_scan(union node* list, stralloc* reasons);

/* the verdict as one minified JSON object written to b: {"harness":"confirm",...} when reasons
 * is not empty, {"harness":"ok","ast":[..]} when it is. text is sh_format() of list. */
void sh_harness_json(buffer* b, union node* list, const stralloc* reasons, const stralloc* text);

/* the whole mode: parse, scan, print the confirm line, wait for y/n, run.
 * sets sh->exitcode; the caller exits with it. */
void sh_harness_run(void);

#endif /* HARNESS_H */
