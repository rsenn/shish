# Builtin group templates: ENABLE_<GROUP>_BUILTINS switches the x-tier builtins of a package on
# in one go (cmake/Builtins.cmake). Groups are additive with the minimal+default baseline and with
# each other; -DBUILTIN_<NAME>=ON|OFF still wins over a group. ENABLE_ALL_BUILTINS wins over all groups.
#
#   COREUTILS    GNU coreutils programs, plus the find/xargs/which/hostname helpers and filters
#   TEXTUTILS    awk grep sed
#   PROCPS       procps-ng tools and skill/snice
#   HARNESS      COREUTILS + TEXTUTILS + PROCPS + digest (a test-harness toolbox)
#   COMPRESSION  compress uncompress (digest is a checksum, not a compressor: HARNESS / ENABLE_ALL_BUILTINS)
#   ARCHIVER     tar
#
# Shared sources (chgrp/chown, mkdir -> chmod, mv -> rm, skill/snice, stat/ps -> id_name, text/dfa,
# text/awk, text/sed, uncompress -> compress) need nothing here: builtins.map names them per line.

set(BUILTIN_GROUP_COREUTILS
    basename cat chgrp chmod chown cp cut date dirname env find head hostname id link ln ls mkdir mktemp mv nl
    paste readlink realpath rm rmdir seq sleep sort split stat tail tee timeout touch tr uname uniq unlink wc
    which xargs)
set(BUILTIN_GROUP_TEXTUTILS awk grep sed)
set(BUILTIN_GROUP_PROCPS free pgrep pkill ps skill snice uptime vmstat)
set(BUILTIN_GROUP_HARNESS ${BUILTIN_GROUP_COREUTILS} ${BUILTIN_GROUP_TEXTUTILS} ${BUILTIN_GROUP_PROCPS} digest)
set(BUILTIN_GROUP_COMPRESSION compress uncompress)
set(BUILTIN_GROUP_ARCHIVER tar)

set(BUILTIN_GROUPS COREUTILS TEXTUTILS PROCPS HARNESS COMPRESSION ARCHIVER)
