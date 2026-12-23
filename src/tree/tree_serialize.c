#include "../tree_ser.h"
#include "../../lib/alloc.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"

/* ---------------- Atom interning (frequency-sorted) ---------------- */

typedef struct {
  const char* str;
  size_t len, count, id;
} atom_t;

typedef struct {
  atom_t* items;
  size_t size, capacity;
} atoms_t;

static int
atom_add(atoms_t* t, const char* s, size_t len) {
  if(!s)
    s = "";

  for(size_t i = 0; i < t->size; i++) {
    if(t->items[i].len == len && (len == 0 || byte_diff(t->items[i].str, len, s) == 0)) {
      t->items[i].count++;
      return 1;
    }
  }

  if(t->size == t->capacity) {
    size_t ncap = t->capacity ? t->capacity * 2 : 64;
    atom_t* ni;

    if(!(ni = alloc_re(t->items, ncap * sizeof(*ni))))
      return 0;

    t->items = ni;
    t->capacity = ncap;
  }

  t->items[t->size].str = s;
  t->items[t->size].len = len;
  t->items[t->size].count = 1;
  t->items[t->size].id = t->size;
  t->size++;
  return 1;
}

static int
atom_cmp(const void* a, const void* b) {
  const atom_t *ea = a, *eb = b;

  if(ea->count != eb->count)
    return (ea->count < eb->count) ? 1 : -1;

  if(ea->len != eb->len)
    return (ea->len < eb->len) ? -1 : 1;

  return ea->len ? byte_diff(ea->str, ea->len, eb->str) : 0;
}

static size_t
atom_find(const atoms_t* t, const char* s, size_t len) {
  if(!s)
    s = "";

  for(size_t i = 0; i < t->size; i++)
    if(t->items[i].len == len && (len == 0 || byte_equal(t->items[i].str, len, s)))
      return t->items[i].id;

  return 0;
}

/* ---------------- Node visit & layout map ---------------- */

typedef struct {
  const node_t* ptr;
  size_t rel_off; /* offset inside staging node buffer */
} slot_t;

typedef struct {
  slot_t* slots;
  size_t count, capacity;
} map_t;

static int
collect(map_t* m, atoms_t* atoms, const node_t* n) {
  for(; n; n = n->next) {
    int already = 0;

    for(size_t i = 0; i < m->count; i++) {
      if(m->slots[i].ptr == n) {
        already = 1;
        break;
      }
    }

    if(already)
      continue;

    if(m->count == m->capacity) {
      size_t ncap = m->capacity ? m->capacity * 2 : 64;
      slot_t* ns;

      if(!(ns = alloc_re(m->slots, ncap * sizeof(*ns))))
        return 0;

      m->slots = ns;
      m->capacity = ncap;
    }

    size_t idx = m->count++;
    m->slots[idx].ptr = n;
    m->slots[idx].rel_off = 0;

    switch(n->id) {
      case N_SIMPLECMD:
        if(!collect(m, atoms, n->ncmd.rdir))
          return 0;
        if(!collect(m, atoms, n->ncmd.vars))
          return 0;
        if(!collect(m, atoms, n->ncmd.args))
          return 0;
        break;
      case N_PIPELINE:
        if(!collect(m, atoms, n->npipe.cmds))
          return 0;
        break;
      case N_NOT:
        if(!collect(m, atoms, n->nnot.pipeline))
          return 0;
        break;
      case N_TIME:
        if(!collect(m, atoms, n->ntime.pipeline))
          return 0;
        break;
      case N_AND:
      case N_OR:
        if(!collect(m, atoms, n->nandor.left))
          return 0;
        if(!collect(m, atoms, n->nandor.right))
          return 0;
        break;
      case N_SUBSHELL:
      case N_BRACEGROUP:
        if(!collect(m, atoms, n->ngrp.rdir))
          return 0;
        if(!collect(m, atoms, n->ngrp.cmds))
          return 0;
        break;
      case N_FOR:
        if(n->nfor.varn && !atom_add(atoms, n->nfor.varn, str_len(n->nfor.varn)))
          return 0;
        if(!collect(m, atoms, n->nfor.rdir))
          return 0;
        if(!collect(m, atoms, n->nfor.cmds))
          return 0;
        if(!collect(m, atoms, n->nfor.args))
          return 0;
        break;
      case N_CASE:
        if(!collect(m, atoms, n->ncase.rdir))
          return 0;
        if(!collect(m, atoms, n->ncase.list))
          return 0;
        if(!collect(m, atoms, n->ncase.word))
          return 0;
        break;
      case N_CASENODE:
        if(!collect(m, atoms, n->ncasenode.pats))
          return 0;
        if(!collect(m, atoms, n->ncasenode.cmds))
          return 0;
        break;
      case N_IF:
        if(!collect(m, atoms, n->nif.rdir))
          return 0;
        if(!collect(m, atoms, n->nif.cmd0))
          return 0;
        if(!collect(m, atoms, n->nif.cmd1))
          return 0;
        if(!collect(m, atoms, n->nif.test))
          return 0;
        break;
      case N_WHILE:
      case N_UNTIL:
        if(!collect(m, atoms, n->nloop.rdir))
          return 0;
        if(!collect(m, atoms, n->nloop.cmds))
          return 0;
        if(!collect(m, atoms, n->nloop.test))
          return 0;
        break;
      case N_FUNCTION:
        if(n->nfunc.name && !atom_add(atoms, n->nfunc.name, str_len(n->nfunc.name)))
          return 0;
        if(!collect(m, atoms, (const node_t*)n->nfunc.next))
          return 0;
        if(!collect(m, atoms, n->nfunc.body))
          return 0;
        break;
      case N_LIST:
        if(!collect(m, atoms, n->nlist.rdir))
          return 0;
        if(!collect(m, atoms, n->nlist.cmds))
          return 0;
        break;
      case N_ARG:
        if(!collect(m, atoms, n->narg.list))
          return 0;
        break;
      case N_REDIR:
        if(!collect(m, atoms, n->nredir.word))
          return 0;
        if(!collect(m, atoms, n->nredir.data))
          return 0;
        if(!collect(m, atoms, n->nredir.delim))
          return 0;
        break;
      case N_ARGSTR:
        if(!atom_add(atoms, n->nargstr.view.str, n->nargstr.view.len))
          return 0;
        break;
      case N_ARGPARAM:
        if(n->nargparam.name && !atom_add(atoms, n->nargparam.name, str_len(n->nargparam.name)))
          return 0;
        if(!collect(m, atoms, n->nargparam.word))
          return 0;
        break;
      case N_ARGCMD:
        if(!collect(m, atoms, n->nargcmd.list))
          return 0;
        break;
      case N_ARGARITH:
        if(!collect(m, atoms, n->nargarith.tree))
          return 0;
        break;
      case A_NUM: break;
      case A_TERNARY:
        if(!collect(m, atoms, n->narithternary.cond))
          return 0;
        if(!collect(m, atoms, n->narithternary.ontrue))
          return 0;
        if(!collect(m, atoms, n->narithternary.onfalse))
          return 0;
        break;
      default:
        if(n->id >= A_UNARYMINUS && n->id <= A_POSTINCR) {
          if(!collect(m, atoms, n->narithunary.node))
            return 0;
        } else {
          if(!collect(m, atoms, n->narithbinary.left))
            return 0;

          if(!collect(m, atoms, n->narithbinary.right))
            return 0;
        }

        break;
    }
  }
  return 1;
}

static size_t
find_idx(const map_t* m, const node_t* p) {
  if(!p)
    return (size_t)-1;

  for(size_t i = 0; i < m->count; i++)
    if(m->slots[i].ptr == p)
      return i;

  return (size_t)-1;
}

/* ---------------- Fixup staging ---------------- */

typedef struct {
  size_t pos;        /* byte offset in nodes_sa where reserved slot begins */
  size_t target_idx; /* index into map */
} fixup_t;

static int
emit_loc(buffer* b, struct location loc) {
  return buffer_putuleb128(b, loc.line) && buffer_putuleb128(b, loc.column) && buffer_putuleb128(b, loc.offset);
}

static int
emit_ptr(buffer* b, fixup_t** fixups, size_t* nfix, size_t* capfix, const map_t* m, const node_t* target) {
  size_t tidx, pos;
  char pad[FMT_ULEB128];

  if((tidx = find_idx(m, target)) == (size_t)-1)
    return buffer_putuleb128(b, 0);

  if(*nfix == *capfix) {
    size_t ncap = *capfix ? *capfix * 2 : 64;
    fixup_t* nf;

    if(!(nf = alloc_re(*fixups, ncap * sizeof(*nf))))
      return 0;

    *fixups = nf;
    *capfix = ncap;
  }

  pos = b->p;
  byte_fill(pad, sizeof(pad), 0x80);
  pad[FMT_ULEB128 - 1] = 0;

  if(!buffer_put(b, pad, FMT_ULEB128))
    return 0;

  (*fixups)[(*nfix)++] = (fixup_t){pos, tidx};
  return 1;
}

static int
stage_nodes(buffer* b, map_t* map, const atoms_t* atoms, int strip_loc, fixup_t** fixups, size_t* nfix, size_t* capfix) {
  *nfix = 0;

  for(size_t i = 0; i < map->count; i++) {
    const node_t* n = map->slots[i].ptr;
    unsigned int nflags = 0;

    map->slots[i].rel_off = ((stralloc*)b->cookie)->len;

    if(n->ncmd.bgnd)
      nflags |= NODE_F_BGND;
    if(n->id == N_TIME && n->ntime.posix)
      nflags |= NODE_F_POSIX;
    if(n->id == N_FOR && n->nfor.has_in)
      nflags |= NODE_F_HAS_IN;
    if(!strip_loc && (n->id == N_FOR || n->id == N_FUNCTION || n->id == N_ARGSTR || n->id == N_ARGPARAM))
      nflags |= NODE_F_HAS_LOC;
    if(n->id == N_FOR && n->nfor.varn)
      nflags |= NODE_F_HAS_VARN;
    if((n->id == N_FUNCTION && n->nfunc.name) || (n->id == N_ARGPARAM && n->nargparam.name))
      nflags |= NODE_F_HAS_NAME;

    if(!buffer_putuleb128(b, (uint64)n->id) || !buffer_putuleb128(b, nflags) ||
       !emit_ptr(b, fixups, nfix, capfix, map, (n->id == N_FUNCTION) ? (const node_t*)n->nfunc.next : n->next))
      return 0;

    switch(n->id) {
      case N_SIMPLECMD:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->ncmd.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->ncmd.vars) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->ncmd.args))
          return 0;
        break;
      case N_PIPELINE:
        if(!buffer_putuleb128(b, n->npipe.ncmd) || !emit_ptr(b, fixups, nfix, capfix, map, n->npipe.cmds))
          return 0;
        break;
      case N_NOT:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nnot.pipeline))
          return 0;
        break;
      case N_TIME:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->ntime.pipeline))
          return 0;
        break;
      case N_AND:
      case N_OR:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nandor.left) || !emit_ptr(b, fixups, nfix, capfix, map, n->nandor.right))
          return 0;
        break;
      case N_SUBSHELL:
      case N_BRACEGROUP:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->ngrp.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->ngrp.cmds))
          return 0;
        break;
      case N_FOR:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nfor.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->nfor.cmds) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->nfor.args))
          return 0;
        if(n->nfor.varn && !buffer_putuleb128(b, atom_find(atoms, n->nfor.varn, str_len(n->nfor.varn))))
          return 0;
        if(!strip_loc && !emit_loc(b, n->nfor.loc))
          return 0;
        break;
      case N_CASE:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->ncase.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->ncase.list) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->ncase.word))
          return 0;
        break;
      case N_CASENODE:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->ncasenode.pats) || !emit_ptr(b, fixups, nfix, capfix, map, n->ncasenode.cmds))
          return 0;
        break;
      case N_IF:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nif.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->nif.cmd0) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->nif.cmd1) || !emit_ptr(b, fixups, nfix, capfix, map, n->nif.test))
          return 0;
        break;
      case N_WHILE:
      case N_UNTIL:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nloop.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->nloop.cmds) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->nloop.test))
          return 0;
        break;
      case N_FUNCTION:
        if(n->nfunc.name && !buffer_putuleb128(b, atom_find(atoms, n->nfunc.name, str_len(n->nfunc.name))))
          return 0;
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nfunc.body))
          return 0;
        if(!strip_loc && !emit_loc(b, n->nfunc.loc))
          return 0;
        break;
      case N_LIST:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nlist.rdir) || !emit_ptr(b, fixups, nfix, capfix, map, n->nlist.cmds))
          return 0;
        break;
      case N_ARG:
        if(!buffer_putuleb128(b, n->narg.flag) || !emit_ptr(b, fixups, nfix, capfix, map, n->narg.list))
          return 0;
        break;
      case N_REDIR:
        if(!buffer_putuleb128(b, n->nredir.flag) || !buffer_putsleb128(b, (int64)n->nredir.fdes) || !emit_ptr(b, fixups, nfix, capfix, map, n->nredir.word) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->nredir.data) || !emit_ptr(b, fixups, nfix, capfix, map, n->nredir.delim))
          return 0;
        break;
      case N_ARGSTR:
        if(!buffer_putuleb128(b, n->nargstr.flag) || !buffer_putuleb128(b, atom_find(atoms, n->nargstr.view.str, n->nargstr.view.len)))
          return 0;
        if(!strip_loc && !emit_loc(b, n->nargstr.loc))
          return 0;
        break;
      case N_ARGPARAM:
        if(!buffer_putuleb128(b, n->nargparam.flag))
          return 0;
        if(n->nargparam.name && !buffer_putuleb128(b, atom_find(atoms, n->nargparam.name, str_len(n->nargparam.name))))
          return 0;
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->nargparam.word) || !buffer_putsleb128(b, (int64)n->nargparam.numb))
          return 0;
        if(!strip_loc && !emit_loc(b, n->nargparam.loc))
          return 0;
        break;
      case N_ARGCMD:
        if(!buffer_putuleb128(b, n->nargcmd.flag) || !emit_ptr(b, fixups, nfix, capfix, map, n->nargcmd.list))
          return 0;
        break;
      case N_ARGARITH:
        if(!buffer_putuleb128(b, n->nargarith.flag) || !emit_ptr(b, fixups, nfix, capfix, map, n->nargarith.tree))
          return 0;
        break;
      case A_NUM:
        if(!buffer_putsleb128(b, n->narithnum.num) || !buffer_putuleb128(b, n->narithnum.base))
          return 0;
        break;
      case A_TERNARY:
        if(!emit_ptr(b, fixups, nfix, capfix, map, n->narithternary.cond) || !emit_ptr(b, fixups, nfix, capfix, map, n->narithternary.ontrue) ||
           !emit_ptr(b, fixups, nfix, capfix, map, n->narithternary.onfalse))
          return 0;
        break;
      default:
        if(n->id >= A_UNARYMINUS && n->id <= A_POSTINCR) {
          if(!emit_ptr(b, fixups, nfix, capfix, map, n->narithunary.node))
            return 0;
        } else {
          if(!emit_ptr(b, fixups, nfix, capfix, map, n->narithbinary.left) || !emit_ptr(b, fixups, nfix, capfix, map, n->narithbinary.right))
            return 0;
        }

        break;
    }

    buffer_flush(b);
  }

  return 1;
}

int
tree_serialize(buffer* b, const node_t* root, unsigned int flags, int* err) {
  int ok = 0, strip_loc = (flags & TREE_SER_STRIP_LOC) != 0;
  atoms_t table = {0};
  map_t map = {0};
  fixup_t* fixups = NULL;
  size_t nfix = 0, capfix = 0, root_idx = 0;
  stralloc atoms, nodes;
  char tmp[FMT_ULEB128];
  uint64 root_off = 0;

  stralloc_init(&atoms);
  stralloc_init(&nodes);

  if(!collect(&map, &table, root)) {
    if(err)
      *err = TREE_SER_ERR_OOM;

    goto done;
  }

  if(table.size > 1)
    qsort(table.items, table.size, sizeof(*table.items), atom_cmp);

  for(size_t i = 0; i < table.size; i++)
    table.items[i].id = i;

  if(!stralloc_catb(&atoms, tmp, fmt_uleb128(tmp, table.size))) {
    if(err)
      *err = TREE_SER_ERR_OOM;

    goto done;
  }

  for(size_t i = 0; i < table.size; i++) {
    if(!stralloc_catb(&atoms, tmp, fmt_uleb128(tmp, table.items[i].len)) ||
       (table.items[i].len && !stralloc_catb(&atoms, table.items[i].str, table.items[i].len))) {
      if(err)
        *err = TREE_SER_ERR_OOM;

      goto done;
    }
  }

  stralloc_zero(&nodes);
  {
    buffer nb = BUFFER_INIT_SA(&nodes);

    if(!stage_nodes(&nb, &map, &table, strip_loc, &fixups, &nfix, &capfix)) {
      if(err)
        *err = TREE_SER_ERR_OOM;

      goto done;
    }
  }

  if((root_idx = find_idx(&map, root)) != (size_t)-1) {
    stralloc packed;
    size_t nodes_base = 0, cursor, fi = 0, prev_rel = 0, cur_slot = 0, *slot_new_off, *new_off;

    /* Converge root_offset ULEB128 length + blob-absolute node offsets */
    size_t root_len = fmt_uleb128(NULL, atoms.len + nodes.len + FMT_ULEB128);

    for(int iter = 0; iter < 4; iter++) {
      size_t nlen;

      nodes_base = root_len + atoms.len;
      root_off = nodes_base + map.slots[root_idx].rel_off + 1;

      if((nlen = fmt_uleb128(NULL, root_off)) == root_len)
        break;

      root_len = nlen;
    }

    /* Compact each reserved FMT_ULEB128 pointer slot to canonical ULEB128 */
    stralloc_init(&packed);

    /* Rebuild rel_off while stripping trailing padding from placeholders */
    if(!(slot_new_off = alloc_zero((nfix ? nfix : 1) * sizeof(*slot_new_off)))) {
      stralloc_free(&packed);

      if(err)
        *err = TREE_SER_ERR_OOM;

      goto done;
    }

    /* Map each node's rel_off to its compacted offset */
    if(!(new_off = alloc_zero((map.count ? map.count : 1) * sizeof(*new_off)))) {
      alloc_free(slot_new_off);
      stralloc_free(&packed);

      if(err)
        *err = TREE_SER_ERR_OOM;

      goto done;
    }

    for(size_t i = 0; i < map.count; i++) {
      size_t nstart = map.slots[i].rel_off;
      size_t nend = (i + 1 < map.count) ? map.slots[i + 1].rel_off : nodes.len;
      new_off[i] = packed.len;

      for(size_t p = nstart; p < nend;) {
        if(fi < nfix && fixups[fi].pos == p) {
          uint64 target = nodes_base + map.slots[fixups[fi].target_idx].rel_off + 1;
          char enc[FMT_ULEB128];

          if(!stralloc_catb(&packed, enc, fmt_uleb128(enc, target))) {
            alloc_free(new_off);
            alloc_free(slot_new_off);
            stralloc_free(&packed);

            if(err)
              *err = TREE_SER_ERR_OOM;

            goto done;
          }

          p += FMT_ULEB128;
          fi++;
        } else {
          size_t next_fix = (fi < nfix && fixups[fi].pos < nend) ? fixups[fi].pos : nend;

          if(!stralloc_catb(&packed, nodes.s + p, next_fix - p)) {
            alloc_free(new_off);
            alloc_free(slot_new_off);
            stralloc_free(&packed);

            if(err)
              *err = TREE_SER_ERR_OOM;

            goto done;
          }

          p = next_fix;
        }
      }

      (void)prev_rel;
      (void)cur_slot;
      (void)cursor;
    }

    /* Second pass over packed with exact compacted new_off targets */
    stralloc_zero(&packed);
    fi = 0;

    for(size_t i = 0; i < map.count; i++) {
      size_t nstart = map.slots[i].rel_off;
      size_t nend = (i + 1 < map.count) ? map.slots[i + 1].rel_off : nodes.len;
      map.slots[i].rel_off = packed.len;

      for(size_t p = nstart; p < nend;) {
        if(fi < nfix && fixups[fi].pos == p) {
          uint64 target = nodes_base + new_off[fixups[fi].target_idx] + 1;
          char enc[FMT_ULEB128];

          if(!stralloc_catb(&packed, enc, fmt_uleb128(enc, target))) {
            alloc_free(new_off);
            alloc_free(slot_new_off);
            stralloc_free(&packed);

            if(err)
              *err = TREE_SER_ERR_OOM;

            goto done;
          }

          p += FMT_ULEB128;
          fi++;
        } else {
          size_t next_fix = (fi < nfix && fixups[fi].pos < nend) ? fixups[fi].pos : nend;

          if(!stralloc_catb(&packed, nodes.s + p, next_fix - p)) {
            alloc_free(new_off);
            alloc_free(slot_new_off);
            stralloc_free(&packed);

            if(err)
              *err = TREE_SER_ERR_OOM;

            goto done;
          }

          p = next_fix;
        }
      }
    }

    root_off = nodes_base + map.slots[root_idx].rel_off + 1;
    stralloc_free(&nodes);
    nodes = packed;
    alloc_free(new_off);
    alloc_free(slot_new_off);
  }

  if(buffer_putuleb128(b, root_off) || buffer_putsa(b, &atoms) || buffer_putsa(b, &nodes)) {
    if(err)
      *err = TREE_SER_ERR_IO;

    goto done;
  }

  ok = 1;

  if(err)
    *err = TREE_SER_OK;

done:
  alloc_free(fixups);
  alloc_free(map.slots);
  alloc_free(table.items);
  stralloc_free(&atoms);
  stralloc_free(&nodes);
  return ok;
}