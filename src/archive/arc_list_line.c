#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <time.h>
#include <archive_entry.h>
#include "../../lib/stralloc.h"
#include "../../lib/str.h"
#include "../../lib/fmt.h"

/* appends n copies of c */
static void
arc_pad(stralloc* out, size_t n, char c) {
  while(n--)
    stralloc_catc(out, c);
}

/* appends one listing line for e, ending in a newline.
 *
 *   ARC_LIST_NAME    "d/a\n"
 *   ARC_LIST_GNU_TV  "-rw-r--r-- user/group      2 2026-12-17 02:54 d/a\n"
 *                    "d/sl -> a", "d/hl link to d/a" as GNU tar -tv
 *
 *   size_t*  ugw  running width of "user/group size", shared by the lines of
 *                 one listing (minimum 19, only grows); may be NULL */
int
arc_list_line(stralloc* out, struct archive_entry* e, int style, size_t* ugw) {
  const char *name = archive_entry_pathname(e), *s;
  char num[FMT_ULONG];
  size_t w = 19, ug = 0, sl;
  time_t mt;
  struct tm* tm;

  if(!name)
    name = "";

  int utc = style & ARC_LIST_UTC;

  style &= ~ARC_LIST_UTC;

  if(style == ARC_LIST_GNU_TV) {
    const char *user = archive_entry_uname(e), *group = archive_entry_gname(e);

    s = archive_entry_strmode(e);
    stralloc_catb(out, s, 10);
    stralloc_catc(out, ' ');

    if(user && *user)
      ug += str_len(user), stralloc_cats(out, user);
    else
      ug += fmt_ulong(num, (unsigned long)archive_entry_uid(e)), stralloc_catulong(out, (unsigned long)archive_entry_uid(e));

    stralloc_catc(out, '/'), ug++;

    if(group && *group)
      ug += str_len(group), stralloc_cats(out, group);
    else
      ug += fmt_ulong(num, (unsigned long)archive_entry_gid(e)), stralloc_catulong(out, (unsigned long)archive_entry_gid(e));

    /* devices show "major,minor" in the size column */
    if(archive_entry_filetype(e) == AE_IFCHR || archive_entry_filetype(e) == AE_IFBLK) {
      sl = fmt_ulong(num, (unsigned long)archive_entry_rdevmajor(e));
      num[sl++] = ',';
      sl += fmt_ulong(num + sl, (unsigned long)archive_entry_rdevminor(e));
    } else {
      sl = fmt_ulonglong(num, (unsigned long long)(archive_entry_size_is_set(e) ? archive_entry_size(e) : 0));
    }

    if(ugw) {
      if(*ugw > w)
        w = *ugw;
      if(ug + 1 + sl > w)
        w = ug + 1 + sl;
      *ugw = w;
    } else if(ug + 1 + sl > w)
      w = ug + 1 + sl;

    arc_pad(out, w - ug - sl, ' ');
    stralloc_catb(out, num, sl);
    stralloc_catc(out, ' ');

    mt = archive_entry_mtime(e);
    if((tm = utc ? gmtime(&mt) : localtime(&mt))) {
      char ts[32];
      size_t tl = strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M", tm);
      stralloc_catb(out, ts, tl);
    }
    stralloc_catc(out, ' ');
  }

  stralloc_cats(out, name);

  if(archive_entry_filetype(e) == AE_IFDIR && (!*name || name[str_len(name) - 1] != '/'))
    stralloc_catc(out, '/');

  if(style == ARC_LIST_GNU_TV) {
    if(archive_entry_filetype(e) == AE_IFLNK && (s = archive_entry_symlink(e))) {
      stralloc_cats(out, " -> ");
      stralloc_cats(out, s);
    } else if((s = archive_entry_hardlink(e))) {
      stralloc_cats(out, " link to ");
      stralloc_cats(out, s);
    }
  }

  return stralloc_catc(out, '\n') ? 0 : -1;
}

#endif
