#include "../archive.h"

#include <archive_entry.h>
#ifndef ARC_NO_PASSWD
#include <grp.h>
#include <pwd.h>
#endif

#ifndef ARC_NO_PASSWD
#define ARC_PWNAME(p) ((struct passwd*)(p))->pw_name
#define ARC_GRNAME(g) ((struct group*)(g))->gr_name
#else
#define ARC_PWNAME(p) ""
#define ARC_GRNAME(g) ""
#endif

/* --owner --group --numeric-owner --mode --mtime on the entry about to be written */
void
arc_add_override(struct arc_add* add, struct archive_entry* e) {
  struct arc_override* o = &add->ov;

#ifdef __wasi__
  /* WASI's stat has no permission bits: store what a umask-022 user would have */
  if(!archive_entry_perm(e))
    archive_entry_set_perm(e, archive_entry_filetype(e) == AE_IFDIR ? 0755 : 0644);
#endif

  if(o->set_uid) {
#ifndef ARC_NO_PASSWD
    struct passwd* pw = o->numeric ? NULL : getpwuid((uid_t)o->uid);
#else
    void* pw = NULL;
#endif

    archive_entry_set_uid(e, o->uid);
    archive_entry_set_uname(e, o->uname ? o->uname : pw ? ARC_PWNAME(pw) : "");
  }

  if(o->set_gid) {
#ifndef ARC_NO_PASSWD
    struct group* gr = o->numeric ? NULL : getgrgid((gid_t)o->gid);
#else
    void* gr = NULL;
#endif

    archive_entry_set_gid(e, o->gid);
    archive_entry_set_gname(e, o->gname ? o->gname : gr ? ARC_GRNAME(gr) : "");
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
