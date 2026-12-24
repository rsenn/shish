#ifndef EXEC_H
#define EXEC_H

#include "../lib/uint32.h"
#include <stdlib.h>
#include <sys/types.h>

enum hash { H_PROGRAM = 0, H_EXEC = 1, H_SBUILTIN = 2, H_BUILTIN = 4, H_FUNCTION = 8 };

enum execflag { X_EXEC = 1, X_NOWAIT = 2 };

#define EXECFLAG_NAMES (const char*[]){"X_EXEC", "X_NOWAIT"}

static inline const char*
exec_kind_name(enum hash id) {
  switch(id) {
    case H_PROGRAM: return "H_PROGRAM";
    case H_EXEC: return "H_EXEC";
    case H_SBUILTIN: return "H_SBUILTIN";
    case H_BUILTIN: return "H_BUILTIN";
    case H_FUNCTION: return "H_FUNCTION";
  }

  return "?";
}

struct command {
  enum hash id;
  union {
    char* path;
    union node* fn;
    struct builtin_cmd* builtin;
    void* ptr;
  };
};

struct exechash {
  struct exechash* next;
  uint32 hash;
  unsigned int hits;
  char* name; /* name of builtin, function or command */
  struct command cmd;
  int mask;
};

#define EXEC_HASHBITS 5
#define EXEC_HASHSIZE (1 << EXEC_HASHBITS)
#define EXEC_HASHMASK (EXEC_HASHSIZE - 1)

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define EXIT_ERROR 2
#define EXIT_NOEXEC 126
#define EXIT_NOTFOUND 127
#define EXIT_SYNERROR (256 + EXIT_ERROR)
#define EXIT_EXPERROR EXIT_ERROR
#define EXIT_ASSGNERR EXIT_ERROR
#define EXIT_REDIRERR EXIT_ERROR

union node;

/* Snapshot of the function list (head + per-node next pointers) so a subshell
   can restore the parent's view on exit. functions defined or redefined inside
   the subshell get unlinked from the parent's list on restore; nodes are not
   freed because the exec_hash cache may still reference them. */
struct func_snapshot {
  size_t n;
  union node** nodes;
  void* maps; /* the "hash A:T B:T" maps (a copy of the list), see exec_map_save() */
};

extern struct exechash* exec_hashtbl[EXEC_HASHSIZE];

/* errno of the last failed candidate in exec_hash()/exec_path(): ENOENT, or EACCES/EISDIR when
 * something matched but was not executable. Plain errno is clobbered before the caller looks. */
extern int exec_lasterrno;

/* pid of the program exec_program() is waiting for, 0 otherwise; read by
   signal handlers (timeout) that must kill it */
extern volatile pid_t exec_child_pid;

/* a redirection of the command exec_command() was about to run failed. Resolved as late as
 * possible, so only visible here; fatal to a non-interactive shell for a special builtin (POSIX 2.8.1) */
extern int exec_redir_error;
extern int exec_via_command;
extern int exec_subshell_depth;

char* exec_check(char* path);
char* exec_path(char* name);
int exec_command(struct command* cmd, int argc, char** argv, enum execflag);
int exec_error(void);
int exec_program(char* path, char** argv, enum execflag);
uint32 exec_hashstr(const char* s);
struct exechash* exec_create(char* name, uint32 hash);
struct exechash* exec_lookup(char* name, uint32* hashptr);
struct command exec_hash(char* name, int mask);
int exec_map_add(const char* from, const char* to); /* "hash NAME:TYPE NAME:TYPE" */
int exec_map_del(const char* from);
void exec_map_each(void (*fn)(const char*, const char*, const char*, const char*, void*), void* arg);
void exec_map_apply(struct command* cmd, char** argv, int mask); /* a lookup result through the maps; mask: kinds the target may not be */
void* exec_map_save(void);                                       /* a subshell's copy-on-entry of the maps */
void exec_map_restore(void* saved);
void exec_hash_invalidate_all(void); /* forget every remembered command location */
struct command exec_search(char* name, int mask);
void exec_function_enter(void);
void exec_function_leave(void);
void exec_function_retire(union node* fn);
int exec_type(char* name, int mask, int force_path, int type_name, int print_path, int all);

void exec_functions_save(struct func_snapshot* snap);
void exec_functions_restore(struct func_snapshot* snap);

#endif /* EXEC_H */
