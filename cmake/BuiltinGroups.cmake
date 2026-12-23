# Builtin group templates: ENABLE_<GROUP>_BUILTINS switches the x-tier builtins of a package on
# in one go (cmake/Builtins.cmake). Groups are additive with the minimal+default baseline and with
# each other; -DBUILTIN_<NAME>=ON|OFF still wins over a group. ENABLE_ALL_BUILTINS wins over all groups.
#
#   COREUTILS    GNU coreutils programs, plus the find/xargs/which/hostname helpers and filters
#   TEXTUTILS    awk grep sed
#   PROCPS       procps-ng tools and skill/snice
#   HARNESS      COREUTILS + TEXTUTILS + PROCPS + digest (a test-harness toolbox)
#   COMPRESS     compress uncompress (digest is a checksum, not a compressor: HARNESS / ENABLE_ALL_BUILTINS)
#   ARCHIVER     tar
#
# Shared sources (chgrp/chown, mkdir -> chmod, mv -> rm, skill/snice, stat/ps -> id_name, text/dfa,
# text/awk, text/sed, uncompress -> compress) need nothing here: builtins.map names them per line.

set(BUILTIN_GROUP_COREUTILS
    basename cat chgrp chmod chown cp cut date dirname env find head hostname id link ln ls mkdir mkfifo mktemp mv nl
    paste readlink realpath rm rmdir seq sleep sort split stat tail tee timeout touch tr uname uniq unlink wc
    which xargs)
set(BUILTIN_GROUP_TEXTUTILS awk grep sed)
set(BUILTIN_GROUP_PROCPS free pgrep pkill ps skill snice uptime vmstat)
set(BUILTIN_GROUP_HARNESS ${BUILTIN_GROUP_COREUTILS} ${BUILTIN_GROUP_TEXTUTILS} ${BUILTIN_GROUP_PROCPS} digest)
set(BUILTIN_GROUP_COMPRESS compress uncompress)
set(BUILTIN_GROUP_ARCHIVER tar)

# Base sets: they replace the default tiers instead of adding to them.
#
#   POSIX    what the POSIX Shell Command Language calls built-in: special and intrinsic utilities,
#            plus false, pwd and true (":" is always there, "." comes with "source")
#   MINIMAL  POSIX minus the ones that are also a program in /bin: false kill pwd true
set(BUILTIN_BASE_POSIX
    alias break cd command continue eval exec exit export false fc getopts hash jobs kill pwd read readonly return
    set shift source times trap true type ulimit umask unset wait)
set(BUILTIN_BASE_MINIMAL ${BUILTIN_BASE_POSIX})
list(REMOVE_ITEM BUILTIN_BASE_MINIMAL false kill pwd true)

set(BUILTIN_GROUPS COREUTILS TEXTUTILS PROCPS HARNESS COMPRESS ARCHIVER)
