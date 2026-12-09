#include "shutil.h"

#ifdef SHUTIL_EXPORT
#include "../json.h"
#include "../../lib/stralloc.h"

/* {"message":"..","line":N,"column":N} into shutil_err, reusing its buffer.
 *
 *   const char*  msg     message text
 *   size_t       len     its length
 *   unsigned     line    1-based, 0 when the error has no source position
 *   unsigned     column  likewise
 * ----------------------------------------------------------------------- */
void
shutil_fail_at(const char* msg, size_t len, unsigned line, unsigned column) {
  buffer b;
  struct json j;

  shutil_err.len = 0;
  buffer_tosa(&b, &shutil_err);
  json_init(&j, &b, 0);
  j.minify = 1;
  json_open(&j, '{');
  json_key(&j, "message");
  json_str(&j, msg, len);
  json_kuint(&j, "line", line);
  json_kuint(&j, "column", column);
  json_close(&j, '}');
  buffer_flush(&b);
  stralloc_nul(&shutil_err);
}
#endif
