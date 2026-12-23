#include "../byte.h"
#include "../strview.h"

strview
strview_trim(const strview* src, const char* charset, unsigned int charsetlen) {
  size_t len = src->len;
  const char* str = byte_triml(src->str, &len, charset, charsetlen);
  return (strview){str, byte_trimr(str, len, charset, charsetlen)};
}
