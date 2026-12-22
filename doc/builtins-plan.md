# Plan: builtins an LLM is likely to use

Status: **plan, nothing implemented** (2026-12-22).

## How the numbers were made

Estimates, not measurements. Calibrated on existing builtins (static MinSizeRel, x86_64,
text of the builtin's own object): about 10 bytes per source line.

| existing | lines | text bytes |
|---|---|---|

LOC is new source including help text, without tests. Size is added text, assuming the in-tree
`lib/` primitives; a first user of a libc facility pays more.

`#` is the rank by likely LLM use (1 = most likely), a judgement, not a measurement.

## Small (up to 150 lines)

| # | tool | dir | LOC | bytes | note |
|---|---|---|---|---|---|
| 5 | `nohup` | proc | 60 | 600 | ignore SIGHUP, redirect to `nohup.out` |
| 9 | `nproc` | core | 40 | 400 | |
| 16 | `whoami` | core | 20 | 200 | shares `id`'s name lookup |
| 18 | `printenv` | core | 40 | 300 | |
| 19 | `pidof` | proc | 60 | 500 | a mode of `pgrep` |
| 20 | `killall` | proc | 80 | 700 | a mode of `pkill` |
| 22 | `setsid` | proc | 50 | 500 | |
| 23 | `tac` | text | 90 | 800 | |
| 26 | `truncate` | fs | 90 | 900 | |
| 27 | `yes` | core | 30 | 300 | must stop on EPIPE |
| 28 | `rev` | text | 60 | 500 | |
| 31 | `sync` | fs | 25 | 200 | |
| 32 | `tty` | core | 30 | 300 | |
| 33 | `logname` | core | 20 | 200 | |
| 34 | `mkfifo` | fs | 60 | 500 | |
| 35 | `shuf` | text | 130 | 1200 | |
| 36 | `fold` | text | 120 | 1100 | |
| 37 | `cksum` | text | 90 | 1100 | CRC table computed at run time |
| 38 | `flock` | proc | 130 | 1300 | |
| 39 | `nice` | proc | 60 | 500 | |

## Medium (150 to 600 lines)

| # | tool | dir | LOC | bytes | note |
|---|---|---|---|---|---|
| 6 | `file` | fs | 350 | 5000 | a short magic table, not libmagic |
| 7 | `du` | fs | 250 | 2800 | walker as in `find` |
| 8 | `tree` | fs | 250 | 2500 | |
| 10 | `df` | fs | 180 | 1900 | `statvfs`, mount list |
| 12 | `xxd` | text | 300 | 3000 | with `-r` |
| 12 | `od` | text | 400 | 4000 | |
| 13 | `base64` | text | 150 | 1300 | plus `base32` for 200 bytes |
| 15 | `ss` | extra | 450 | 5000 | listening sockets from `/proc/net`, Linux only |
| 17 | `comm` | text | 160 | 1500 | |
| 20 | `column` | text | 200 | 2000 | |
| 21 | `cmp` | text | 170 | 1600 | |
| 24 | `install` | fs | 250 | 2200 | on top of the `cp` code |
| 25 | `strings` | text | 150 | 1300 | |
| 29 | `join` | text | 350 | 3500 | |
| 30 | `numfmt` | text | 300 | 3000 | |
| 40 | `realpath --relative-to` | fs | 150 | 1200 | extends the builtin |
| 41 | `lsof` | proc | 450 | 4500 | files and ports of processes, Linux only |
| 42 | `pstree` | proc | 200 | 2000 | reuses the `ps` reader |
| 43 | `watch` | proc | 180 | 1700 | |

## Big (over 600 lines)

| # | tool | dir | LOC | bytes | note |
|---|---|---|---|---|---|
| 1 | `diff` | text | 900 | 9000 | Myers; `-u -r -q -w -N` |
| 2 | `patch` | text | 800 | 8000 | unified diffs, `-p -R --dry-run` |
| 3 | `rg` | text | 700 | 7000 | front end on the `grep` engine, `.gitignore` rules |
| 4 | `jq` | text | 3500 | 35000 | a language of its own (`text/jq/`), a useful subset |
| 14 | `unzip` | extra | 700 | 7000 | if libarchive is not linked; 200 lines on top of it |
| 14 | `zip` | extra | 800 | 8000 | same |
| 44 | `top` | proc | 700 | 7000 | batch mode (`-b`) first |

## Totals

| group | tools | LOC | added text |
|---|---|---|---|
| small | 20 | 1,300 | 12 KB |
| medium | 19 | 4,900 | 50 KB |
| big | 7 | 8,100 | 81 KB |
| all | 46 | 14,300 | 143 KB |

The static all-builtins binary has 1,551 KB of text, so everything adds about 9 %.

## Order

1. `diff`, `patch`: an agent cannot work around their absence.
2. The small group up to rank 28.
3. `file`, `du`, `tree`, `df`, `xxd`, `base64`, `comm`, `cmp`.
4. `rg`, then `jq` (design first).
5. The rest on demand.

Each new builtin needs: an entry in `builtins.map`, a filter form if it reads or writes a stream
(see the pipeline plan in `TODO.md`), a test `tests/builtin-<name>.sh` that compares with the
system tool, and a `MinSizeRel` size before and after.
