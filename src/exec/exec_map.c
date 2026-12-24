#include "builtin_config.h"

#if BUILTIN_HASH

#include "../builtin.h"
#include "../exec.h"
#include "../../lib/alloc.h"
#include "../../lib/path.h"
#include "../../lib/str.h"

/* "hash ls:* ls:builtin": what a command word runs instead of what the search found.
 * A pattern is NAME:TYPE; * matches anything in either half. Types: function,
 * sbuiltin, builtin, external (none: the search found nothing). The best match wins:
 * most literal characters in the name, then a literal type, then the one added first.
 * ----------------------------------------------------------------------- */
struct execmap {
  struct execmap* next;
  char *fname, *ftype; /* the pattern, one string cut at its last colon */
  char *tname, *ttype; /* the target, same */
};

static struct execmap* exec_maps;

/* "name:type" -> a copy cut at the last colon; *type points after the cut, NULL without a colon */
static char*
map_cut(const char* s, char** type) {
  char* d = str_dup(s);
  size_t n = str_len(d);

  while(n && d[n - 1] != ':')
    n--;

  *type = n ? d + n : NULL;

  if(n)
    d[n - 1] = '\0';

  return d;
}

static const char*
map_type(const struct command* cmd) {
  if(!cmd->ptr)
    return "none";

  switch(cmd->id) {
    case H_FUNCTION: return "function";
    case H_PROGRAM: return "external";
    case H_BUILTIN: return "builtin";
    default: return "sbuiltin";
  }
}

/* the search mask that leaves one kind of command findable (H_PROGRAM cannot be masked) */
static int
map_mask(const char* type) {
  if(!str_diff(type, "function"))
    return H_SBUILTIN | H_BUILTIN;
  if(!str_diff(type, "builtin"))
    return H_SBUILTIN | H_FUNCTION;
  if(!str_diff(type, "sbuiltin"))
    return H_FUNCTION | H_BUILTIN;
  if(!str_diff(type, "external"))
    return H_SBUILTIN | H_FUNCTION | H_BUILTIN;

  return 0;
}

static int
map_glob(const char* pat, const char* s) {
  return path_fnmatch(pat, str_len(pat), s, str_len(s), 0) == 0;
}

int
exec_map_add(const char* from, const char* to) {
  struct execmap *m, **pp;
  char *ft, *tt, *fn = map_cut(from, &ft), *tn = map_cut(to, &tt);

  if(!ft || !tt) {
    alloc_free(fn);
    alloc_free(tn);
    return 0;
  }

  for(pp = &exec_maps; (m = *pp); pp = &m->next)
    if(!str_diff(m->fname, fn) && !str_diff(m->ftype, ft))
      break;

  if(!m) {
    m = alloc(sizeof(*m));
    m->next = NULL;
    m->fname = fn;
    m->ftype = ft;
    *pp = m;
  } else
    alloc_free(fn);

  /* an old target may still be some running command's argv[0]: not freed */
  m->tname = tn;
  m->ttype = tt;
  return 1;
}

int
exec_map_del(const char* from) {
  struct execmap *m, **pp;
  char *ft, *fn = map_cut(from, &ft);
  int ret = 0;

  for(pp = &exec_maps; ft && (m = *pp); pp = &m->next)
    if(!str_diff(m->fname, fn) && !str_diff(m->ftype, ft)) {
      *pp = m->next; /* m and its strings stay allocated: argv[0] may point at them */
      ret = 1;
      break;
    }

  alloc_free(fn);
  return ret;
}

/* call fn(from-name, from-type, to-name, to-type) for every map, in the order added */
void
exec_map_each(void (*fn)(const char*, const char*, const char*, const char*, void*), void* arg) {
  struct execmap* m;

  for(m = exec_maps; m; m = m->next)
    fn(m->fname, m->ftype, m->tname, m->ttype, arg);
}

/* a copy of the maps for a subshell to restore on exit: its "hash A:T B:T" must not leak out.
 * The strings are shared (they are never freed), the nodes are not (a map may be changed in place).
 * ----------------------------------------------------------------------- */
void*
exec_map_save(void) {
  struct execmap *m, *head = NULL, **pp = &head;

  for(m = exec_maps; m; m = m->next) {
    *pp = alloc(sizeof(*m));
    **pp = *m;
    pp = &(*pp)->next;
  }

  *pp = NULL;
  return head;
}

void
exec_map_restore(void* saved) {
  struct execmap *m, *next;

  /* the nodes only; argv[0] may still point at their strings */
  for(m = exec_maps; m; m = next) {
    next = m->next;
    alloc_free(m);
  }

  exec_maps = saved;
}

/* replace *cmd (what the search found for argv[0]) by the best matching map's target,
 * whose name then becomes argv[0]; nothing changes when no map matches or the target
 * does not exist. skip is added to the search mask ("command" never runs a function).
 * ----------------------------------------------------------------------- */
void
exec_map_apply(struct command* cmd, char** argv, int skip) {
  struct execmap *m, *best = NULL;
  const char *type = map_type(cmd), *name;
  unsigned score, top = 0;
  struct command found;
  int mask;
  const char* p;

  for(m = exec_maps; m; m = m->next) {
    if(!map_glob(m->fname, argv[0]) || !map_glob(m->ftype, type))
      continue;

    for(score = 1, p = m->fname; *p; p++)
      score += 2 * (*p != '*' && *p != '?' && *p != '[');

    score += m->ftype[0] != '*';

    if(score > top) {
      top = score;
      best = m;
    }
  }

  if(!best)
    return;

  name = !str_diff(best->tname, "*") ? argv[0] : best->tname;
  mask = map_mask(best->ttype);
  found = exec_hash((char*)name, mask | skip);

  if(!found.ptr)
    return;

  /* the mask cannot hide a program, and an unmasked kind may still come back: check the kind */
  if(best->ttype[0] != '*' && str_diff(best->ttype, map_type(&found)))
    return;

  *cmd = found;
  argv[0] = (char*)name;
}

#endif /* BUILTIN_HASH */
