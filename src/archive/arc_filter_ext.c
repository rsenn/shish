#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

#include "../../lib/str.h"

static const struct {
  const char *ext, *name;
} arc_exts[] = {
    {".gz", "gzip"},   {".tgz", "gzip"},   {".bz2", "bzip2"}, {".tbz2", "bzip2"}, {".tbz", "bzip2"}, {".tb2", "bzip2"},
    {".xz", "xz"},     {".txz", "xz"},     {".Z", "compress"}, {".taz", "compress"}, {".lzma", "lzma"}, {".tlz", "lzma"},
    {".lz", "lzip"},   {".lzo", "lzop"},   {".lz4", "lz4"},    {".zst", "zstd"},     {".tzst", "zstd"},
};

const char*
arc_filter_ext(const char* path) {
  size_t n = str_len(path), i;

  for(i = 0; i < sizeof(arc_exts) / sizeof(arc_exts[0]); i++) {
    size_t e = str_len(arc_exts[i].ext);

    if(n > e && str_equal(path + n - e, arc_exts[i].ext))
      return arc_exts[i].name;
  }

  return NULL;
}

#endif
