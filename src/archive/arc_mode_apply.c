#include "../archive.h"

#if defined(HAVE_LIBARCHIVE) && HAVE_LIBARCHIVE

/* chmod-style CHANGES ("0644", "go-w", "a+rX,u=rw") applied to mode, the way GNU tar's
 * --mode does it (no umask). 0 ok, -1 not a valid spec */
int
arc_mode_apply(const char* spec, unsigned* mode, int is_dir) {
  const char* p = spec;
  unsigned orig = *mode;

  if(*p >= '0' && *p <= '7') {
    unsigned m = 0;

    for(; *p >= '0' && *p <= '7'; p++)
      m = m << 3 | (unsigned)(*p - '0');

    if(*p)
      return -1;

    *mode = m & 07777;
    return 0;
  }

  for(;;) {
    unsigned who = 0;
    int op;

    for(; *p == 'u' || *p == 'g' || *p == 'o' || *p == 'a'; p++)
      who |= *p == 'u' ? 0700 : *p == 'g' ? 0070 : *p == 'o' ? 0007 : 0777;

    if(!who)
      who = 0777;

    if(*p != '+' && *p != '-' && *p != '=')
      return -1;

    while(*p == '+' || *p == '-' || *p == '=') {
      unsigned perm = 0, special = 0;

      op = *p++;

      for(; *p == 'r' || *p == 'w' || *p == 'x' || *p == 'X' || *p == 's' || *p == 't'; p++) {
        switch(*p) {
          case 'r': perm |= 0444; break;
          case 'w': perm |= 0222; break;
          case 'x': perm |= 0111; break;
          case 'X':
            if(is_dir || (orig & 0111))
              perm |= 0111;
            break;
          case 's': special |= (who & 0700 ? 04000 : 0) | (who & 0070 ? 02000 : 0); break;
          case 't': special |= who & 0007 ? 01000 : 0; break;
        }
      }

      perm &= who;

      if(op == '+')
        *mode |= perm | special;
      else if(op == '-')
        *mode &= ~(perm | special);
      else
        *mode = (*mode & ~(who | special)) | perm | special;
    }

    if(*p == ',') {
      p++;
      continue;
    }

    return *p ? -1 : 0;
  }
}

#endif
