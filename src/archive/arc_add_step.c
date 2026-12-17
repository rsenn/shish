#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include <archive.h>
#include <archive_entry.h>
#include <sys/stat.h>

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

    return 1;
  }

  if((r = archive_read_next_header(add->da, &e)) == ARCHIVE_EOF) {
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

  if(archive_write_header(add->io->ar, e) != ARCHIVE_OK)
    return arc_add_fail(add, add->io->ar);

  add->last = e;

  if(S_ISREG(archive_entry_mode(e)) && archive_entry_size(e) > 0)
    add->entry = e;
  else if(archive_write_finish_entry(add->io->ar) != ARCHIVE_OK)
    return arc_add_fail(add, add->io->ar);

  return 1;
}

#endif
