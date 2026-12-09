#include "shutil.h"

#ifdef PHALANX_REACTOR
#include "../../lib/byte.h"

/* the one policy directive this build can enforce: "mode neutralise|reject". Blank lines and
 * #-comments are skipped; any other line (the allowlist directives of SPEC 6.1) makes the whole
 * policy unsupported, so a policy that cannot be enforced never runs as if it were.
 *
 *   const char*  p  policy text, 0 = the default
 *   size_t       n  its length
 *
 * returns PHALANX_NEUTRALISE, PHALANX_REJECT or PHALANX_UNSUPPORTED */
int
phalanx_mode(const char* p, size_t n) {
  int mode = PHALANX_NEUTRALISE;
  const char* e = p + n;

  while(p < e) {
    const char* nl = p + byte_chr(p, (size_t)(e - p), '\n');
    const char* le = nl;

    while(p < le && (*p == ' ' || *p == '\t'))
      p++;

    while(le > p && (le[-1] == ' ' || le[-1] == '\t' || le[-1] == '\r'))
      le--;

    if(p < le && *p != '#') {
      size_t l = (size_t)(le - p);

      if(l == 15 && byte_equal(p, l, "mode neutralise"))
        mode = PHALANX_NEUTRALISE;
      else if(l == 11 && byte_equal(p, l, "mode reject"))
        mode = PHALANX_REJECT;
      else
        return PHALANX_UNSUPPORTED;
    }

    p = nl + 1;
  }

  return mode;
}
#endif
