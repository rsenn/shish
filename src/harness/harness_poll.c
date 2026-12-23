#include "../harness.h"

#ifdef HARNESS_MODE
#include "../../lib/byte.h"
#include "../../lib/str.h"
#include "../../lib/stralloc.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#define PROMPT "harness> "

static void
say(const char* s) {
  send(harness_control_fd, s, str_len(s), MSG_NOSIGNAL);
}

/* a message is its lines up to an empty one; returns its length, 0 if incomplete */
static size_t
message(const stralloc* sa) {
  size_t i;

  for(i = 0; i < sa->len; i++)
    if(sa->s[i] == '\n' && (i == 0 || sa->s[i - 1] == '\n'))
      return i + 1;

  return 0;
}

/* a controller that is waiting gets the harness prompt now, and the shell waits for it:
 * messages are applied until an empty one or the end of the connection */
void
harness_poll(void) {
  static stralloc in;
  char buf[1024];
  ssize_t n;
  size_t len;
  const char* ev;
  size_t evlen;
  int c, fl;

  /* forked children leave the channel alone */
  if(harness_listen_fd == -1 || getpid() != harness_owner)
    return;

  if((c = accept(harness_listen_fd, NULL, NULL)) == -1)
    return;

  harness_control_fd = fcntl(c, F_DUPFD_CLOEXEC, HARNESS_FD + 1);
  close(c);

  if(harness_control_fd == -1)
    return;

  /* the connection blocks: nothing else runs meanwhile */
  fl = fcntl(harness_control_fd, F_GETFL);
  fcntl(harness_control_fd, F_SETFL, fl & ~O_NONBLOCK);

  in.len = 0;

  /* what the IO trap saw while no one was connected */
  if((ev = harness_event_take(&evlen)))
    send(harness_control_fd, ev, evlen, MSG_NOSIGNAL);

  say(PROMPT);

  for(;;) {
    while((len = message(&in))) {
      int ret;

      if(len == 1) {
        say("ok\n");
        goto done;
      }

      ret = harness_apply(in.s, len);
      byte_copy(in.s, in.len - len, in.s + len);
      in.len -= len;
      say(ret ? "error\n" PROMPT : "ok\n" PROMPT);
    }

    if((n = recv(harness_control_fd, buf, sizeof(buf), 0)) > 0) {
      stralloc_catb(&in, buf, n);
      continue;
    }

    if(n == -1 && errno == EINTR)
      continue;

    break;
  }

done:
  close(harness_control_fd);
  harness_control_fd = -1;
}
#endif
