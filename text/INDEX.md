# text/ index (read this first; paths relative to text/)
Self-contained text engines built on lib/, each behind a thin builtin in src/builtin/.

Task -> files:
- regular expressions (POSIX BRE/ERE): dfa/*.c, dfa.h; used by grep, sed, awk, expr (src/re-compat.h picks dfa or <regex.h>)
- sed: sed/*.c, sed.h; builtin: src/builtin/filter/builtin_sed.c
- awk: awk/*.c, awk.h; builtin: src/builtin/extra/builtin_awk.c

Key files:
dfa.h 144 - public regex API
dfa/dfa_parse.c 628 - pattern -> syntax
dfa/dfa_compile.c 44 - syntax -> program
dfa/dfa_run.c 245 - matcher
dfa/dfa_bt.c 250 - backtracking matcher
dfa/dfa_replace.c 368 - substitution
sed.h 104
sed/sed_parse.c 506 - script -> commands
sed/sed_cycle.c 461 - per-line execution
awk.h 118
awk/awk_lex.c 464 - tokens
awk/awk_parse.c 1369 - program -> tree
awk/awk_exec.c 838 - evaluation
awk/awk_builtin.c 462 - built-in functions
awk/awk_io.c 475 - records, files, pipes
