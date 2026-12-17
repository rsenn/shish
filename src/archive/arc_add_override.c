#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive_entry.h>
#include <grp.h>
#include <pwd.h>

/* --owner --group --numeric-owner --mode --mtime on the entry about to be written */
void
arc_add_override(struct arc_add* add, struct archive_entry* e) {
  struct arc_override* o = &add->ov;

  if(o->set_uid) {
    struct passwd* pw = o->numeric ? NULL : getpwuid((uid_t)o->uid);

    archive_entry_set_uid(e, o->uid);
    archive_entry_set_uname(e, o->uname ? o->uname : pw ? pw->pw_name : "");
  }

  if(o->set_gid) {
    struct group* gr = o->numeric ? NULL : getgrgid((gid_t)o->gid);

    archive_entry_set_gid(e, o->gid);
    archive_entry_set_gname(e, o->gname ? o->gname : gr ? gr->gr_name : "");
  }

  if(o->numeric) {
    if(!o->set_uid)
      archive_entry_set_uname(e, "");

    if(!o->set_gid)
      archive_entry_set_gname(e, "");
  }

  if(o->mode) {
    unsigned m = archive_entry_perm(e);

    if(arc_mode_apply(o->mode, &m, archive_entry_filetype(e) == AE_IFDIR) == 0)
      archive_entry_set_perm(e, m);
  }

  if(o->set_mtime)
    archive_entry_set_mtime(e, o->mtime, 0);
}

#endif
