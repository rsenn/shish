#include "builtin_config.h"

#if BUILTIN_HASH

#include "../builtin.h"
#include "../fdtable.h"
#include "../exec.h"
#include "../../lib/alloc.h"
#include "../../lib/fmt.h"
#include "../../lib/buffer.h"
#include "../../lib/str.h"

/* print the "hits    command" table (no options / default output)
 * ----------------------------------------------------------------------- */
static void
hash_print_table(void) {
  unsigned int i, n;
  struct exechash* h;
  char num[FMT_ULONG];

  buffer_puts(fd_out->w, "hits    command\n");

  for(i = 0; i < EXEC_HASHSIZE; i++) {
    for(h = exec_hashtbl[i]; h; h = h->next) {
      if(h->cmd.id == H_FUNCTION)
        continue;
      if(h->cmd.id == H_PROGRAM && h->mask == -1)
        continue;

      /* print hits right-aligned */
      n = fmt_ulong(num, h->hits);
      num[n] = '\0';
      buffer_putnspace(fd_out->w, (n = 4 - n));
      buffer_puts(fd_out->w, num);

      /* print command left aligned in next column */
      buffer_putnspace(fd_out->w, 4 + (n > 0 ? 0 : n));

      switch(h->cmd.id) {
        case H_PROGRAM: buffer_puts(fd_out->w, h->cmd.path); break;
        case H_EXEC:
        case H_SBUILTIN: buffer_putm_internal(fd_out->w, h->name, " (special builtin)", NULL); break;
        case H_BUILTIN: buffer_putm_internal(fd_out->w, h->name, " (builtin)", NULL); break;
      }

      buffer_putnlflush(fd_out->w);
    }
  }
}

static void hash_print_map(const char*, const char*, const char*, const char*, void*);

/* -l: print in a form that can be fed straight back in as a script to
 * recreate the table -- only H_PROGRAM entries have a pathname "-p"
 * can reuse, so entries hashed as a builtin/function/special builtin
 * are skipped (there's no "-p"-shaped way to re-hash those anyway).
 * ----------------------------------------------------------------------- */
static void
hash_print_reusable(void) {
  unsigned int i;
  struct exechash* h;

  for(i = 0; i < EXEC_HASHSIZE; i++)
    for(h = exec_hashtbl[i]; h; h = h->next)
      if(h->cmd.id == H_PROGRAM && h->mask != -1)
        buffer_putm_internal(fd_out->w, "hash -p ", h->cmd.path, " ", h->name, "\n", NULL);

  exec_map_each(hash_print_map, NULL);

  buffer_flush(fd_out->w);
}

/* a name:type pattern (a command word never has a colon-type suffix) */
static int
hash_ismap(const char* s) {
  return str_chr(s, ':') < str_len(s);
}

static void
hash_print_map(const char* fn, const char* ft, const char* tn, const char* tt, void* arg) {
  (void)arg;
  buffer_putm_internal(fd_out->w, "hash '", fn, ":", ft, "' '", tn, ":", tt, "'\n", NULL);
}

/* -r: forget every remembered command location. Unlike
 * exec_hash_invalidate_all() (which forces a re-search after PATH
 * changes but keeps each slot for reuse), this actually frees every
 * entry.
 * ----------------------------------------------------------------------- */
static void
hash_forget_all(void) {
  unsigned int i;
  struct exechash *h, *next;

  for(i = 0; i < EXEC_HASHSIZE; i++) {
    for(h = exec_hashtbl[i]; h; h = next) {
      next = h->next;

      if(h->cmd.id == H_PROGRAM)
        alloc_free(h->cmd.path);

      alloc_free(h->name);
      alloc_free(h);
    }

    exec_hashtbl[i] = NULL;
  }
}

/* -d name: forget one remembered command location
 * ----------------------------------------------------------------------- */
static int
hash_forget(char* name) {
  uint32 hash = exec_hashstr(name);
  struct exechash **hp, *h;

  for(hp = &exec_hashtbl[hash & EXEC_HASHMASK]; (h = *hp); hp = &h->next) {
    if(h->hash == hash && !str_diff(h->name, name)) {
      *hp = h->next;

      if(h->cmd.id == H_PROGRAM)
        alloc_free(h->cmd.path);

      alloc_free(h->name);
      alloc_free(h);
      return 1;
    }
  }

  return 0;
}

/* -p pathname name: remember 'name' as located at 'pathname', without
 * searching PATH for it -- taken on faith, same as bash's "-p"; a
 * wrong pathname just fails the next time 'name' runs. Overwrites any
 * existing entry for 'name', of any kind.
 * ----------------------------------------------------------------------- */
static void
hash_set(char* name, char* pathname) {
  /* exec_lookup() only writes back through its hashptr param on a
     cache hit -- pre-compute it here, or exec_create() below hashes
     the new entry by a garbage value nothing will look up correctly. */
  uint32 hash = exec_hashstr(name);
  struct exechash* entry = exec_lookup(name, &hash);

  if(!entry)
    entry = exec_create(name, hash);
  else if(entry->cmd.id == H_PROGRAM)
    alloc_free(entry->cmd.path);

  entry->cmd.id = H_PROGRAM;
  entry->cmd.path = str_dup(pathname);
  entry->mask = 0;
  entry->hits = 0;
}

/* hash built-in
 *
 * usage: hash [-lr] [-p pathname name] [-d name ...] [name ...]
 * ----------------------------------------------------------------------- */
const char help_hash[] = "    Remember (or forget) resolved command locations.\n"
                         "\n"
                         "    -r              forget every remembered command location\n"
                         "    -l              print remembered locations, reusable as input\n"
                         "    -d name         forget one remembered command location\n"
                         "    -p pathname name    remember name as located at pathname\n"
                         "    name            look up and remember name's location\n"
                         "    from:type to:type   run to:type whenever the search finds from:type;\n"
                         "                    * matches anything; types: function sbuiltin builtin\n"
                         "                    external (none: not found); e.g. hash 'ls:*' ls:builtin\n"
                         "    -d from:type    remove such a mapping\n"
                         "\n"
                         "    With no options or names, print the \"hits  command\" table.\n";

int
builtin_hash(int argc, char* argv[]) {
  int i = 1, ret = 0;
  int opt_r = 0, opt_l = 0, opt_d = 0, opt_p = 0;
  char* pathname = NULL;

  for(; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
    switch(argv[i][1]) {
      case 'r': opt_r = 1; break;
      case 'l': opt_l = 1; break;
      case 'd': opt_d = 1; break;

      case 'p':
        opt_p = 1;

        if(argv[i][2])
          pathname = &argv[i][2];
        else if(i + 1 < argc)
          pathname = argv[++i];
        else
          return builtin_errmsg(argv, "-p", "option requires an argument");

        break;

      default: return builtin_invopt(argv);
    }
  }

  if(opt_r) {
    hash_forget_all();
    return 0;
  }

  if(opt_p) {
    if(i >= argc)
      return builtin_errmsg(argv, "-p", "requires a name argument");

    for(; i < argc; i++)
      hash_set(argv[i], pathname);

    return 0;
  }

  if(opt_d) {
    if(i >= argc)
      return builtin_errmsg(argv, "-d", "requires a name argument");

    for(; i < argc; i++) {
      if(hash_ismap(argv[i]) ? !exec_map_del(argv[i]) : !hash_forget(argv[i])) {
        builtin_errmsg(argv, argv[i], "not found");
        ret = 1;
      }
    }

    return ret;
  }

  if(opt_l) {
    hash_print_reusable();
    return 0;
  }

  /* "from:type to:type": a mapping, not two names */
  if(argc - i == 2 && hash_ismap(argv[i]) && hash_ismap(argv[i + 1]))
    return exec_map_add(argv[i], argv[i + 1]) ? 0 : 1;

  /* bare names (no options): (re-)hash each, same as the shell would
     do the first time it tries to run them, without actually running
     anything */
  if(i < argc) {
    for(; i < argc; i++) {
      struct command cmd = exec_hash(argv[i], 0);

      if(!cmd.ptr) {
        builtin_errmsg(argv, argv[i], "not found");
        ret = 1;
      }
    }

    return ret;
  }

  hash_print_table();
  return 0;
}
#endif /* BUILTIN_HASH */
