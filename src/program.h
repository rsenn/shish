#ifndef PROGRAM_H
#define PROGRAM_H

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

/* the shell's name (-DPROGRAM_NAME, --with-program-name) and the prefix of its environment variables */
#ifndef PROGRAM_NAME
#define PROGRAM_NAME "shish"
#endif
#ifndef PROGRAM_ENV
#define PROGRAM_ENV "SHISH"
#endif

#endif /* PROGRAM_H */
