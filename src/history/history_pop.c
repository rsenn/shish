#include "../../lib/alloc.h"
#include "../../lib/open.h"
#include "../../lib/str.h"
#include "../../lib/stralloc.h"
#include "../../lib/windoze.h"
#include "../history.h"
#if !WINDOWS_NATIVE
#include <sys/stat.h>
#include <unistd.h>
#endif

/* forget the newest entry again, in the ring and (if it is still the last line there)
 * in the file: `fc` takes its own command line back out of the history.
 * ----------------------------------------------------------------------- */
void
history_pop(void) {
  stralloc enc = {0, 0, 0};
  unsigned int idx;

  if(!history_session_count)
    return;

  idx = (history_session_head + history_session_count - 1) % history_session_cap;
  history_encode(history_session[idx], str_len(history_session[idx]), &enc);
  stralloc_catc(&enc, '\n');

#if !WINDOWS_NATIVE
  {
    struct stat st;
    char tail[512];
    int fd = open_read(history_file_path);

    if(fd != -1) {
      if(enc.len <= sizeof(tail) && fstat(fd, &st) == 0 && (size_t)st.st_size >= enc.len &&
         pread(fd, tail, enc.len, st.st_size - (off_t)enc.len) == (ssize_t)enc.len && !str_diffn(tail, enc.s, enc.len))
        if(truncate(history_file_path, st.st_size - (off_t)enc.len) == -1)
          ; /* the line stays in the file */

      close(fd);
    }
  }
#endif

  alloc_free(history_session[idx]);
  history_session[idx] = NULL;
  history_session_count--;
  stralloc_free(&enc);
}
