# maywrite: can a shell script write? (design, nothing implemented)

`tools/maywrite.js` answers one question without running anything: is a script **provably read-only**?
`tools/dryrun.js` answers the other one: what does it change when it runs? An approval prompt (phalanx)
wants both: the first decides what may run without asking, the second shows what would change.

## Verdicts

| verdict | meaning |
|---|---|
| `read-only` | every construct in the script is known not to write |
| `may-write` | anything else: a write, an unknown construct, a parse error |

Every branch, loop body, function body and substitution is checked, whether or not it would run.
The same script always gets the same verdict: no file, variable or clock is read.

What `read-only` assumes: `PATH`, the environment and the shell's functions and aliases are clean, and
the tools that run are the usual ones. The verdict is about what the script itself says.

## Command line

    maywrite.js [-c SCRIPT]... [FILE]...      without either: one {"command": ...} per stdin line

One JSON line per call:

    {"call":1,"verdict":"may-write","writes":[{"line":1,"column":8,"what":">out","why":"redirection"}]}

Exit status: 0 all read-only, 1 some may write, 2 the tool failed. A caller treats a missing result
line as `may-write`. `main()` has a `.catch`: qjsm loses an error thrown before the first `await`.

## Files

| file | what |
|---|---|
| `tools/maywrite.js` | command line: runs `shparse` (`$SHPARSE`, else `PATH`) with `-r both` |
| `tools/maywrite/analyze.js` | pure: JSON tree -> list of writes; walks every child of every node |
| `tools/maywrite/commands.js` | pure: the command table |

A separate script, because it needs `shparse`, while `dryrun.js` needs `shish.wasm`.
An unknown node kind or flag is `may-write`, so a new parser feature cannot slip through.

## Redirections

`flag` of a `redirect` node is `src/redir.h`:

| flag | operator | read-only when |
|---|---|---|
| 5 | `<` | the target is literal and not under `/dev/tcp`, `/dev/udp` |
| 6, 70, 134 | `>` `>>` `>\|` | the target is literally `/dev/null` |
| 7 | `<>` | the target is literally `/dev/null` (it creates the file) |
| 9, 10 | `<&` `>&` | the word is a literal number or `-` (bash's `>&file` writes) |
| 17, +32 | `<<` `<<-` | always; substitutions in the body are checked |
| 513 | `<<<` | always |

## Commands

The name must be a literal word found in the table; `$cmd`, a path (`./x`, `/bin/cat`) and an unknown
name are `may-write`. A wrong "read-only" is the failure that matters, so options are allowed by list,
never refused by list: GNU tools take more options than shish's builtins, and abbreviated long ones.

| class | commands | rule |
|---|---|---|
| never write | `[ test true false : echo printf cat cut grep head tail wc nl paste tr ls stat readlink realpath basename dirname id uname seq expr which type pwd sleep times wait jobs dirs help digest free ps uptime vmstat pgrep` | any arguments |
| shell state | `cd pushd popd export readonly local unset set shift getopts read break continue return exit umask` | any arguments, see "Names that change the rules" |
| by argument | `sed sort uniq find awk date hostname command env xargs timeout exec compress uncompress tar` | below |
| always may write | `cp mv rm rmdir mkdir mkfifo mktemp touch ln link unlink chmod chown chgrp tee split fetch` | files or network |
| | `kill pkill skill snice ulimit` | processes and limits |
| | `eval . source trap alias fc hash history dump fdtable` | run text that is not seen, or change lookup |

`tee` with only `/dev/null` operands is the one exception of its row.

By argument, each needs all words literal (an expansion or glob can become `-o` or `-delete`):

| command | read-only when |
|---|---|
| `sed` | options in `-n -e -E -r -s -u -z`; the program has no `w`, `W`, `e` command or `s///w`, `s///e` flag; no `-f` |
| `sort` | no `-o`, `--output`, `--compress-program`, `-T`; options from a list |
| `uniq` | at most one operand (the second is the output file) |
| `find` | no `-delete -exec -execdir -ok -okdir -fprint -fprint0 -fprintf -fls`; primaries from a list |
| `awk` | no `-f`; the program has no `>`, `\|`, `system` (coarse: `a>b` counts too) |
| `date` | no `-s`, `--set`; no operand but `+FORMAT` |
| `hostname` | no operand, no `-F` |
| `command env xargs timeout exec` | the command they run is read-only by this table; `command -v/-V` and `exec` with only redirections are |
| `compress uncompress` | `-c` |
| `tar` | `-t` with options from a list |

`xargs` adds words from stdin, so its command must be in "never write".

## Names that change the rules

`may-write` for:

- an assignment to `PATH`, `IFS`, `ENV`, `BASH_ENV`, `SHELLOPTS`, `LD_*`, alone, before a command or
  through `export`, `read`, `local`, `for`
- a function definition whose name is in the table (`cat() { rm x; }`); the body is checked anyway
- `set -o` and `shopt` forms outside `-e -u -x -f -o pipefail`

## Where shells differ

`shparse` is shish's parser; the script may run under bash. A write is only missed when the two parse a
script differently, so:

- a parse error is `may-write`
- bash forms shish reads otherwise (`&>`, `[[ a > b ]]`, `{fd}>`) must end as `may-write`
- bash evaluates a variable used in arithmetic as code (`x='a[$(rm f)]'; echo $((x))`): a variable
  inside `$(( ))` or `(( ))` is `may-write`

## Use by an approval prompt

- `read-only`: may run under "ALWAYS when read-only"; no dry run needed to decide.
- `may-write`: show `writes`, and the `dryrun.js` diff for what would change. Only
  "ALWAYS when read OR write (dangerous!)" skips the question. A dry run without changes never
  turns `may-write` into `read-only`.

## Implementation Plan & Design Review

The design is consistent with `src/redir.h` flags and `builtins.map`. Key review points:

- **Guard against false negatives**: Parameter expansions, globs, or by-arg options in command names, redirection targets, or arguments must trigger `may-write`. Only literal strings are safe. The analyzer must recursively walk `N_ARGCMD`, `N_ARGARITH`, and here-doc bodies.

- **Function definitions shadowing builtins**: A function definition whose name is in the builtin table (e.g., `cat() { rm x; }`) is correctly marked `may-write`, though its body is still checked.

- **Two-layer design**: Layer 1 (can it write?) is in `analyze.js` — the tree walk and command classification. Layer 2 (what does it write?) stays in `phalanx` policy — the dry-run and approval prompt. This keeps the static check deterministic and side-effect-free.

- **Coverage requirement**: `verifyAllBuiltinsClassified(mapPath)` reads `src/builtin/builtins.map` and fails if any name is not in a command class. This prevents a new builtin from silently slipping into "never write" or being missed entirely.

- **Corpus verification**: `scripts/verify-maywrite-corpus.sh` runs every repo script judged `read-only` under both bash and `dryrun.js` in a temp directory, asserting no files are created or modified. This catches parser differences and missed write paths.

- **Installation**: Like `dryrun.js`, the tool installs to `share/shish/tools/maywrite.js` via `CMakeLists.txt`, with entries in `tools/INDEX.md` and `ChangeLog`.
