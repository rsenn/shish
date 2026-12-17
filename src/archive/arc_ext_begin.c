#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>
#include "../../lib/stralloc.h"
#include "../../lib/str.h"
#include <sys/stat.h>

/* 1: a ".." component ("a..b" is fine) */
static int
arc_ext_dotdot(const char* p) {
  while(*p) {
    if(p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2]))
      return 1;

    while(*p && *p++ != '/') {}
  }

  return 0;
}

/* name below the base directory: leading "/" stripped, a ".." component refused
 * ("a..b" is fine). 0 ok, -1 refused */
static int
arc_ext_path(struct arc_ext* ext, const char* name) {
  if(ext->absolute && *name == '/') {
    ext->pb.len = 0;
    ext->rel = 0;
    stralloc_cats(&ext->pb, name);
    stralloc_nul(&ext->pb);
    return arc_ext_dotdot(name) ? -1 : 0;
  }

  while(*name == '/') {
    name++;
    ext->stripped = 1;
  }

  if(arc_ext_dotdot(name))
    return -1;

  ext->pb.len = 0;

  if(ext->base) {
    stralloc_cats(&ext->pb, ext->base);
    stralloc_catc(&ext->pb, '/');
  }

  ext->rel = ext->pb.len;
  stralloc_cats(&ext->pb, name);
  stralloc_nul(&ext->pb);
  return 0;
}

int
arc_ext_begin(struct arc_ext* ext, struct archive_entry* entry) {
  const char *hl = archive_entry_hardlink(entry), *nm;
  int r;

  ext->entry = entry;
  ext->err = ext->warn = NULL;

  if(ext->to_unit) {
    ext->open = 1;
    return 1;
  }

  ext->nb.len = 0;
  stralloc_cats(&ext->nb, archive_entry_pathname(entry));
  stralloc_nul(&ext->nb);

  nm = archive_entry_pathname(entry);

  if(ext->xf && ext->xf->n)
    nm = arc_xform_apply(ext->xf, &ext->tb, nm);

  if(ext->strip) { /* too few components: the member is skipped without a word */
    if(!arc_name_xform(&ext->xb, nm, 0, ext->strip))
      return 0;

    nm = ext->xb.s;
  }

  if(arc_ext_path(ext, nm) != 0) {
    ext->err = "Member name contains '..'";
    return 0;
  }

  archive_entry_set_pathname(entry, ext->pb.s);
  ext->nb.len = 0;
  stralloc_cats(&ext->nb, archive_entry_pathname(entry) + ext->rel);
  stralloc_nul(&ext->nb);

  if(hl) {
    if(ext->strip) {
      if(!arc_name_xform(&ext->xb, hl, 0, ext->strip))
        return 0;

      hl = ext->xb.s;
    }

    if(arc_ext_path(ext, hl) != 0) {
      ext->err = "Member name contains '..'";
      return 0;
    }

    archive_entry_set_hardlink(entry, ext->pb.s);
  }

  if(ext->stripped && !ext->warned) {
    ext->warned = 1;
    ext->warn = "Removing leading `/' from member names";
  }

  ext->stripped = 0;

  if(ext->keep && archive_entry_filetype(entry) != AE_IFDIR) {
    struct stat st;

    if(lstat(ext->pb.s, &st) == 0) {
      ext->err = "Cannot open: File exists";
      return 0;
    }
  }

  if((r = archive_write_header(ext->dw, entry)) < ARCHIVE_WARN) {
    ext->err = archive_error_string(ext->dw);
    return 0;
  }

  ext->open = 1;
  return 1;
}

#endif
