#include "../archive.h"

#include <archive.h>
#include <archive_entry.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../lib/stralloc.h"
#include "../../lib/str.h"
#include "../../lib/byte.h"

/* --remove-files: the directories of the finished root, the last written first */
static void
arc_add_rmdirs(struct arc_add* add) {
  size_t end = add->dirs.len;

  while(end) {
    size_t start = end - 1;

    while(start && add->dirs.s[start - 1])
      start--;

    rmdir(add->dirs.s + start);
    end = start;
  }

  add->dirs.len = 0;
}

/* the name without its leading "/" and "../" (not with -P): "../d/a" -> "d/a", warn names the prefix */
static void
arc_add_strip(struct arc_add* add, struct archive_entry* e) {
  const char *name = archive_entry_pathname(e), *p = name;
  static const char pre[] = "Removing leading `";
  static const char post[] = "' from member names";
  size_t n;

  while(*p == '/' || (p[0] == '.' && p[1] == '.' && p[2] == '/'))
    p += *p == '/' ? 1 : 3;

  if(p == name)
    return;

  if(!add->warned && (n = (size_t)(p - name)) < 40) {
    add->warned = 1;
    byte_copy(add->wbuf, sizeof(pre) - 1, pre);
    byte_copy(add->wbuf + sizeof(pre) - 1, n, name);
    byte_copy(add->wbuf + sizeof(pre) - 1 + n, sizeof(post), post);
    add->warn = add->wbuf;
  }

  archive_entry_set_pathname(e, *p ? p : ".");
}

/* a failure abandons the root; the message stays in add->err */
static int
arc_add_fail(struct arc_add* add, struct archive* ar) {
  add->err = archive_error_string(ar);
  add->entry = NULL;
  add->open = 0;
  return -1;
}

int
arc_add_step(struct arc_add* add, size_t budget) {
  struct archive_entry* e;
  int r;

  add->last = NULL;
  add->soft = 0;
  add->warn = NULL;

  if(!add->open)
    return 0;

  if(add->entry) { /* the data of the current file, one slice */
    char buf[65536];
    la_ssize_t n;

    if((n = archive_read_data(add->da, buf, budget < sizeof(buf) ? budget : sizeof(buf))) < 0)
      return arc_add_fail(add, add->da);

    if(n > 0) {
      if(archive_write_data(add->io->ar, buf, (size_t)n) < 0)
        return arc_add_fail(add, add->io->ar);

      return 1;
    }

    add->entry = NULL;

    if(archive_write_finish_entry(add->io->ar) != ARCHIVE_OK)
      return arc_add_fail(add, add->io->ar);

    if(add->remove)
      unlink(add->src.s);

    return 1;
  }

  if((r = archive_read_next_header(add->da, &e)) == ARCHIVE_EOF) {
    arc_add_rmdirs(add);
    add->open = 0;
    return 0;
  }

  if(r == ARCHIVE_FAILED) { /* one member unreadable: the walk goes on */
    add->err = archive_error_string(add->da);
    add->errnum = archive_errno(add->da);
    add->errname = e ? archive_entry_pathname(e) : NULL;
    add->soft = 1;
    return 1;
  }

  if(r < ARCHIVE_WARN)
    return arc_add_fail(add, add->da);

  if(add->sel && arc_sel_match(add->sel, archive_entry_pathname(e)) < 0)
    return 1;

  if(!add->no_recurse && archive_read_disk_can_descend(add->da))
    archive_read_disk_descend(add->da);

  if(add->sel && arc_sel_old(add->sel, archive_entry_mtime(e), archive_entry_ctime(e)))
    return 1; /* too old: not archived, but a directory is still walked */

  if(!add->absolute)
    arc_add_strip(add, e);

  if(add->xf && add->xf->n) {
    const char* nn = arc_xform_apply(add->xf, &add->tb, archive_entry_pathname(e));

    if(nn == add->tb.s)
      archive_entry_set_pathname(e, nn);
  }

  if(add->newer_than) { /* -u: the stored member is as new or newer */
    time_t m;

    if(arc_idx_get(add->newer_than, archive_entry_pathname(e), &m) && archive_entry_mtime(e) <= m)
      return 1;
  }

  arc_add_override(add, e);

  /* tar formats: the second name of a file is stored as a link to the first */
  if(!add->hard_deref && !S_ISDIR(archive_entry_mode(e)) &&
     (archive_format(add->io->ar) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_TAR) {
    struct archive_entry* spare = NULL;

    if(!add->links && (add->links = archive_entry_linkresolver_new()))
      archive_entry_linkresolver_set_strategy(add->links, archive_format(add->io->ar));

    if(add->links)
      archive_entry_linkify(add->links, &e, &spare);
  }

  /* ARCHIVE_WARN: written, such as a pax name that is stored as its bytes */
  if(archive_write_header(add->io->ar, e) < ARCHIVE_WARN)
    return arc_add_fail(add, add->io->ar);

  add->last = e;

  if(add->remove) { /* a file goes when its data is copied, a directory after its contents */
    const char* sp = archive_entry_sourcepath(e);

    add->src.len = 0;
    stralloc_cats(&add->src, sp ? sp : "");
    stralloc_nul(&add->src);

    if(S_ISDIR(archive_entry_mode(e))) {
      stralloc_catb(&add->dirs, add->src.s, add->src.len + 1);
    } else if(!(S_ISREG(archive_entry_mode(e)) && archive_entry_size(e) > 0)) {
      if(archive_write_finish_entry(add->io->ar) != ARCHIVE_OK)
        return arc_add_fail(add, add->io->ar);

      unlink(add->src.s);
      return 1;
    }
  }

  if(S_ISREG(archive_entry_mode(e)) && archive_entry_size(e) > 0)
    add->entry = e;
  else if(archive_write_finish_entry(add->io->ar) != ARCHIVE_OK)
    return arc_add_fail(add, add->io->ar);

  return 1;
}
