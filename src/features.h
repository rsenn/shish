#ifndef FEATURES_H
#define FEATURES_H

#ifndef WITH_PARAM_RANGE
#define WITH_PARAM_RANGE 1
#endif

/* ${v/pat/rep}, ${v//pat/rep}, ${v/#pat/rep}, ${v/%pat/rep} */
#ifndef WITH_PARAM_REPLACE
#define WITH_PARAM_REPLACE 1
#endif

/* POSIX.1-2024 additions to the shell language: $'...' */
#ifndef WITH_POSIX_2024
#define WITH_POSIX_2024 1
#endif

#endif /* FEATURES_H */
