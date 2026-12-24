#include "../history.h"
#include "../term.h"
#include "../../lib/byte.h"
#include "../../lib/str.h"
#include "../../lib/path.h"
#include "../../lib/windoze.h"

#ifndef NO_LINE_EDITING /* comes in with BUILTIN_HISTORY, whatever the editor does */

#if !WINDOWS_NATIVE
/* decodes history entry <k> (1 = newest) into <out>; 0 if there is none */
static int
term_search_entry(unsigned int k, stralloc* out) {
  stralloc_zero(out);

  if(k >= 1 && k <= history_session_count) {
    const char* s = history_session[(history_session_head + history_session_count - k) % history_session_cap];

    stralloc_copyb(out, s, str_len(s));
    return 1;
  } else if(k > history_session_count) {
    const char* line;
    size_t len;

    if(history_file_entry(k - history_session_count - 1, &line, &len)) {
      history_decode(line, len, out);
      return 1;
    }
  }

  return 0;
}

static int
term_search_contains(const stralloc* hay, const stralloc* needle) {
  size_t i;

  if(needle->len > hay->len)
    return 0;

  for(i = 0; i + needle->len <= hay->len; i++)
    if(!byte_diff(&hay->s[i], needle->len, needle->s))
      return 1;

  return 0;
}

/* first entry at or after <from> (going back in time) containing <query>;
 * 0 if none. the entry is left in <out> */
static unsigned int
term_search_find(const stralloc* query, unsigned int from, stralloc* out) {
  unsigned int k;

  for(k = from ? from : 1; term_search_entry(k, out); k++)
    if(term_search_contains(out, query))
      return k;

  return 0;
}

/* puts entry <k> on the edit line, the cursor at its start */
static void
term_search_goto(unsigned int k) {
  if(history_cursor == 0) {
    stralloc_free(&history_pending);
    stralloc_init(&history_pending);
    stralloc_copy(&history_pending, &term_cmdline);
  }

  history_cursor = k;
  history_show(k);
  term_left(term_pos);
}

/* reads "/pattern<CR>" into <pat>, shown in place of the line; 0: cancelled */
static int
term_search_prompt(char key, stralloc* pat) {
  char c;

  for(;;) {
    term_erase();
    buffer_put(term_output, &key, 1);
    buffer_put(term_output, pat->s, pat->len);
    buffer_flush(term_output);

    if(buffer_getc(&term_input, &c) <= 0 || c == 3 || c == 7 || c == '\033')
      return 0;

    if(c == '\n' || c == '\r')
      return 1;

    if(c == 127 || c == '\b') {
      if(!pat->len)
        return 0;

      pat->len--;
    } else if((unsigned char)c >= ' ') {
      stralloc_catb(pat, &c, 1);
    }
  }
}

/* a shell pattern found anywhere in the line, "^pat" at its start only */
static int
term_search_match(const stralloc* line, const stralloc* pat) {
  stralloc glob;
  int anchored = pat->len && pat->s[0] == '^', ret;

  stralloc_init(&glob);

  if(!anchored)
    stralloc_catb(&glob, "*", 1);

  stralloc_catb(&glob, pat->s + anchored, pat->len - anchored);
  stralloc_catb(&glob, "*", 1);
  ret = !path_fnmatch(glob.s, glob.len, line->s, line->len, 0);
  stralloc_free(&glob);
  return ret;
}

/* (reverse-i-search)`query': line */
static void
term_search_show(const stralloc* query, const stralloc* line, int failed) {
  term_erase();
  buffer_puts(term_output, failed ? "(failed reverse-i-search)`" : "(reverse-i-search)`");
  buffer_put(term_output, query->s, query->len);
  buffer_puts(term_output, "': ");
  buffer_put(term_output, line->s, line->len);
  buffer_flush(term_output);
}
#endif

/* the vi mode history commands.
 *
 *   char           key  '/' older, '?' newer match of a pattern read here
 *                       'n' repeat that search, 'N' the other way
 *                       'G' entry <n> as "history" numbers them, 0: the oldest
 *   unsigned long  n    the count
 * ----------------------------------------------------------------------- */
void
term_vi_history(char key, unsigned long n) {
#if !WINDOWS_NATIVE
  static stralloc pattern;
  static char last;
  stralloc line;
  unsigned int k;

  stralloc_init(&line);

  if(key == 'G') {
    const char* s;
    size_t len, pos = 0;
    unsigned long total = history_session_count;

    while(history_file_next(&pos, &s, &len))
      total++;

    if(!n)
      n = 1;

    if(n <= total)
      term_search_goto(total - n + 1);

    return;
  }

  if(key == '/' || key == '?') {
    stralloc pat;
    int ok;

    stralloc_init(&pat);

    if((ok = term_search_prompt(key, &pat))) {
      /* an empty pattern repeats the previous one */
      if(pat.len) {
        stralloc_copy(&pattern, &pat);
        last = key;
      }
    }

    stralloc_free(&pat);
    term_erase();
    term_complete_redraw();

    if(!ok)
      return;
  }

  if(!last || !pattern.len)
    return;

  if(key == 'n')
    key = last;
  else if(key == 'N')
    key = last == '/' ? '?' : '/';

  for(k = history_cursor;;) {
    if(key == '/')
      k++;
    else if(k)
      k--;

    if(!k || !term_search_entry(k, &line))
      break;

    if(term_search_match(&line, &pattern)) {
      term_search_goto(k);
      break;
    }
  }

  stralloc_free(&line);
#endif
}

/* incremental reverse history search (control-r).
 *
 *   <chars>     narrow the query; the newest entry containing it is shown
 *   ^R          next older match
 *   backspace   shorten the query
 *   ^G ^C       cancel, restore the line as it was
 *   other       accept: the entry becomes the edit line and the key is
 *               handled as usual (enter runs it, arrows edit it)
 * ----------------------------------------------------------------------- */
void
term_search(void) {
#if !WINDOWS_NATIVE
  stralloc query, line, saved;
  unsigned int k = 0, saved_cursor = history_cursor;
  int failed = 0, cancel = 0;
  char c;

  stralloc_init(&query);
  stralloc_init(&line);
  stralloc_init(&saved);
  stralloc_copy(&saved, &term_cmdline);
  stralloc_copy(&line, &term_cmdline);

  term_search_show(&query, &line, 0);

  while(buffer_getc(&term_input, &c) > 0) {
    unsigned int m;
    stralloc found;

    if(c == 18) {
      if(!query.len)
        continue;
      m = 0;
      stralloc_init(&found);
      m = term_search_find(&query, k + 1, &found);
    } else if(c == 127 || c == '\b') {
      if(query.len)
        query.len--;
      stralloc_init(&found);
      m = query.len ? term_search_find(&query, 1, &found) : 0;
      if(!query.len) {
        k = 0;
        stralloc_copy(&line, &saved);
        failed = 0;
        stralloc_free(&found);
        term_search_show(&query, &line, 0);
        continue;
      }
    } else if(c == 7 || c == 3) {
      cancel = 1;
      break;
    } else if(c < 32 || c == '\033') {
      term_input.p--; /* hand the key back to term_read() */
      break;
    } else {
      stralloc_catb(&query, &c, 1);
      stralloc_init(&found);
      m = term_search_find(&query, k, &found);
    }

    if(m) {
      k = m;
      stralloc_copy(&line, &found);
      failed = 0;
    } else {
      failed = 1;
    }

    stralloc_free(&found);
    term_search_show(&query, &line, failed);
  }

  term_erase();

  if(cancel || !k) {
    history_cursor = saved_cursor;
    stralloc_copy(&term_cmdline, &saved);
  } else {
    if(saved_cursor == 0) {
      stralloc_free(&history_pending);
      stralloc_copy(&history_pending, &saved);
    }

    history_cursor = k;
    stralloc_copy(&term_cmdline, &line);
  }

  term_pos = term_cmdline.len;
  term_complete_redraw();

  stralloc_free(&query);
  stralloc_free(&line);
  stralloc_free(&saved);
#endif
}
#endif
