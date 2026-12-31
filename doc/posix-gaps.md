# Shell language gaps to POSIX

Where the shell language of shish differs from POSIX.1-2008, 2017 and 2024. Syntax that bash or ksh add
is in [syntax.md](syntax.md); test suite scores are in [conformance.md](conformance.md).

Probed on 2026-12-30 against a `build/x86_64-linux-gnu` build, compared with `bash --posix` 5.2 and
`dash`. Probes show that a case fails, not that the rest conforms. Every row has its repro in `BUGS`.

## Editions

| Edition | What it is for the shell |
|---|---|
| POSIX.1-2008 (Issue 7) | the base |
| POSIX.1-2017 | the same Issue 7 with two corrigenda folded in: clarifications, no new shell feature |
| POSIX.1-2024 (Issue 8) | new syntax, options and primaries, stricter declaration utilities |

So a 2008 gap is a 2017 gap too.

## Gaps to 2008 and 2017

Ordered by how likely a script is to hit them.

| Gap | shish | Expected | `BUGS` |
|---|---|---|---|
| `a=1 b=$a; echo $b` | empty | `1` | `assignment-prefix-order` |
| `wait` without operands, after a job failed | that job's status | 0 | `wait-all-returns-job-status` |
| `echo "${y-\}}"` | `\}` | `}` | `param-word-escaped-brace` |
| `readonly -p` | `Q="1"` | `readonly Q="1"` | `readonly-p-format` |
| `${#x}`, `?` with a multibyte character in a UTF-8 locale | counts bytes | counts characters | `multibyte-chars` |
| `set -u; echo $!` with no background job | empty, goes on | error | `nounset-bang` |
| `$((a=2, a+1))` | syntax error | `3` | `arith-comma-operator-missing` |
| `$((08))` | `8` | error | `arith-octal-bad-digit` |
| `$((echo a) \| cat)` | syntax error | `a` | `arith-or-subshell-no-fallback` |
| `${u:-<}`, `${u:->x}` | read as redirections | literal text | `lt-gt-in-param-word` |
| aliases and `$(...)` | parsed with the enclosing command | parsed when run | `alias-substitution-in-command-substitution`, `input-not-read-line-wise` |
| `kill -s USR1 $!` of a background pipeline | misses the last stage | reaches it | `wait-background-pipeline-trap` |

## Gaps to 2024

| Addition in 2024 | State |
|---|---|
| `$'...'` | done (`ENABLE_POSIX_2024`) |
| `;&` in `case` | done (`ENABLE_POSIX_2024`) |
| `set -o pipefail` | done |
| `read -d delim` | done |
| `test` `-nt`, `-ot`, `-ef`, `<`, `>` | done |
| `cd -e`, error on `cd ''` | done |
| `ulimit -H -S -a -c -d -n -s -t -v` | done |
| `trap -p` | partial: prints nothing for a default action (`trap-p-defaults`) |
| `export`, `readonly` as declaration utilities | partial: no field splitting, but no tilde expansion (`declaration-tilde`) |
| `command` as a declaration utility | missing: `command export y=$v` splits `$v` (`command-declaration-splits`) |
| `hash` | partial: a `PATH` assignment leaves the old entries listed, and functions are listed (`hash-2024`) |
| `printf` `%n$` numbered arguments | missing (`printf-numbered-args`) |
| special built-ins accept `--` | `.` does not (`dot-double-dash`) |

`{name}>file` is optional in 2024 and missing.

## Accepted differences

Unspecified or undefined in the standard, so not listed in `BUGS`:

- a function may be named like a special built-in (`export() { :; }`)
- `[^...]` in a pattern is a literal `^` set, not a negation
- `$'...'` is expanded inside `"${x-...}"`
- `return` outside a function or dot script does nothing

## Not checked

Job control with a terminal (`fg`, `bg`, `jobs`, stop signals), `fc`, line editing, and the messages in
locales other than C.
