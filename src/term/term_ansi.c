#include "../history.h"
#include "../parse.h"
#include "../../lib/scan.h"
#include "../term.h"
#include "../tree.h"

void
term_ansi(void) {
  char c;
  unsigned long num;
  char buf[16];
  unsigned long i;

  /* when an ANSI code is received, then disable dumb terminal mode */
  /*  term_dumb = 0;*/

  if(term_vi_escape())
    return;

  if(buffer_getc(&term_input, &c) <= 0)
    return;

  if(c != '[')
    return;

  buf[(i = 0)] = '\0';
  do {
    if(buffer_getc(&term_input, &c) <= 0)
      return;

    if(i < sizeof(buf))
      buf[i++] = c;
  } while(parse_isdigit(c) || c == ';');

  /* no digits (ESC [ D) is a count of 1, scan_ulong() stores 0 then on some targets */
  {
    unsigned long v = 0;

    num = scan_ulong(buf, &v) ? v : 1;
  }

  switch(c) {
    case 'A': history_prev(); break;

    case 'B': history_next(); break;

    case 'C': term_right(num); break;

    case 'D': term_left(num); break;

#ifdef WINSIZE_FROM_REPORT
    /* ESC [ 8 ; ROWS ; COLS t, the host's window size report */
    case 't': {
      unsigned long rows = 0, cols = 0;
      unsigned long n = scan_ulong(buf, &num);

      if(num == 8 && buf[n] == ';') {
        n += 1 + scan_ulong(buf + n + 1, &rows);

        if(buf[n] == ';' && scan_ulong(buf + n + 1, &cols) && rows && cols) {
          int changed = term_size.ws_col && term_size.ws_col != cols; /* not the start-up report */

          term_size.ws_row = rows;
          term_size.ws_col = cols;

          if(changed && term_reading)
            term_redraw();
        }
      }
      break;
    }
#endif

    case '~':
      if(num == 2)
        term_insert = !term_insert;
      else if(num == 3)
        term_delete();
      else if(num == 1)
        term_home();
      else if(num == 4)
        term_end();
      break;
  }
}
