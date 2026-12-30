# Shell syntax support

What shish accepts as shell language: always, only in the parser front end, by build option, and not at
all. The base is the Shell Command Language of
[POSIX.1-2024](https://pubs.opengroup.org/onlinepubs/9799919799/utilities/V3_chap02.html).
Builtins and their options are in [builtins.md](builtins.md), test scores in [conformance.md](conformance.md).

Checked on 2026-12-30 against a `build/x86_64-linux-gnu` build, comparing each construct with bash. It is a
list of probed constructs, not a proof of conformance. Update it when the grammar changes.

## 1. Always supported

| Area | Constructs |
|---|---|
| commands | simple commands, assignment prefixes, `\|`, `&&`, `\|\|`, `!`, `;`, `&`, newlines, comments, `\` continuation |
| compound | `{ }`, `( )`, `if`/`elif`/`else`, `for x in`, `for x`, `while`, `until`, `case` (with `;;`) |
| functions | `name() compound-command [redirections]`, also a name with a dash (`a-b()`) |
| quoting | `\`, `'...'`, `"..."` |
| parameters | `$x`, `${x}`, `${10}`, `$@ $* $# $? $- $$ $! $0`, `${#x}`, `- = ? +` with and without `:`, `# ## % %%` |
| substitution | `$(...)`, backquotes, `$((...))`, tilde (also after `=` and `:` in assignments) |
| arithmetic | `+ - * / %`, shifts, comparisons, bit and logic operators, `?:`, assignment operators, octal, hex |
| splitting, globbing | `IFS` field splitting, `*`, `?`, `[...]`, `[!...]`, `[[:class:]]` |
| redirections | `< > >> >\| <> << <<- <& >&`, with a descriptor number; quoted or unquoted here-document delimiter |
| reserved | `time [-p] pipeline` |
| POSIX.1-2024 | `set -o pipefail` |

Beyond POSIX, also always on:

| Construct | Note |
|---|---|
| `**`, `++`, `--` in `$((...))` | |
| `&>file`, `&>>file` | stdout and stderr |
| `n>&m-` | move a descriptor |
| `{a,b}` | lists only; on by default, `set +B` turns it off |
| `${@:off:len}`, `${*/pat/rep}` | with the options of section 3 |

## 2. Parser front end only

`shparse` (`-DBUILD_SHPARSE=ON`, off by default) accepts these. `shish` and `shformat` reject them or read
them as something else. `tools/shast.js` rewrites them into POSIX shell that shish runs:

| Construct | Rewrite | Result | Limits of the rewrite |
|---|---|---|---|
| `<<<word` | `--heredoc` | here-document | rejects some leading `~` words |
| `<(list)`, `>(list)` | `--procsubst` | named pipes under `${TMPDIR:-/tmp}` | needs `mkfifo`; bigger script, `_psN` variables |
| `name+=word` | `--append` | `name=${name}word` | strings only, no arrays or integers |

```sh
shast.js --heredoc --procsubst --append script.sh >posix.sh
shish posix.sh
```

- `shparse -S` (binary AST) does not accept them, and `shast.js -b` rejects them.
- An autotools build of `shparse` does not accept them either (`BUGS: autotools-shparse-no-extensions`).
- `shast.js --dollar-quotes` goes the other way: it rewrites `$'...'` for shells that lack it.

## 3. Build and run-time options

| Syntax | CMake option | Default | Run time |
|---|---|---|---|
| `$'...'` (POSIX.1-2024) | `ENABLE_POSIX_2024` | `ON` | |
| `;&` in `case` (POSIX.1-2024) | `ENABLE_POSIX_2024` | `ON` | |
| `${v:off:len}` | `ENABLE_PARAM_RANGE` | `AUTO`: off with `BUILTINS=posix` or `minimal` | |
| `${v/pat/rep}`, `//`, `/#`, `/%` | `ENABLE_PARAM_REPLACE` | `AUTO`, same rule | |
| alias substitution | `BUILTIN_ALIAS` (nothing to substitute without it) | `AUTO` | |
| `{a,b}` | | | `set -B` / `+B`, on by default |
| pathname expansion | | | `set -f` turns it off |
| `name+=word`, `<<<`, `<()` in `shparse` | `BUILD_SHPARSE` | `OFF` | |

Job control (`ENABLE_JOB_CONTROL`), line editing and history change no script syntax. `set -H` is accepted,
but there is no `!` history expansion.

## 4. Gaps

Behaviour that differs from the standard, by edition, is in [posix-gaps.md](posix-gaps.md).

### POSIX

| Construct | Today | Status |
|---|---|---|
| `$((...))` that is really `$( (...) ...)` | syntax error | `BUGS: arith-or-subshell-no-fallback` |
| `<`, `>` at the start of a `${}` word | read as a redirection | `BUGS: lt-gt-in-param-word` |
| `$(...)` parsed when expanded (aliases) | parsed with the enclosing command | `BUGS: alias-substitution-in-command-substitution` |
| `08` in arithmetic is an error | prints 8 | `BUGS: arith-octal-bad-digit` |

### bash and ksh93 syntax in wide use

"Silent" means no syntax error: the line runs as an ordinary command, so a script goes on with the wrong
result. Those are the dangerous ones. The priority is a proposal.

| Construct | Today | Priority |
|---|---|---|
| `[[ ... ]]`, with `==` patterns and `=~` | silent: `[[: No such file or directory` | high |
| `(( ... ))` command | silent: runs as nested subshells | high |
| `$(<file)` | silent: expands to nothing | high, small |
| `function name { ...; }` | silent, then a syntax error at `}` | high, small |
| indexed and associative arrays, `a=(...)`, `${a[i]}` | syntax error, bad substitution | high, large |
| `for ((i=0; i<n; i++))` | syntax error | high, needs `((` |
| `<<<word` | syntax error (`shparse` only) | high |
| `name+=word` | silent: command not found | shelved, see [append-assign.md](append-assign.md) |
| `<(list)`, `>(list)` | syntax error (`shparse` only) | medium (`BUGS: process-substitution-unsupported`) |
| `;;&` in `case` | syntax error | medium |
| `\|&` | syntax error | medium, small |
| `{1..9}`, `{a..z}` | silent: stays literal | medium, small |
| `,` and `base#digits` in arithmetic | syntax error | medium (`BUGS: arith-comma-operator-missing`) |
| `${!name}`, `${!prefix*}` | bad substitution | medium |
| `${v^^}`, `${v,,}`, `${v@Q}` | bad substitution | medium |
| `select` | silent, then a syntax error at `do` | low |
| `@(...)`, `!(...)` and other extglob patterns | syntax error | low |
| `**` recursive glob | matches like `*` | low |
| `{var}>file` | silent: command not found | low (optional in POSIX.1-2024) |
| `>&file` | the file is not written | low, `&>file` works |
| `$"..."` | keeps the `$` | low |
| `\u`, `\U` in `$'...'` | stays literal | low (not in POSIX) |
| `coproc` | silent: command not found | low |

### Related gaps that are not syntax

Common bash scripts also miss these builtins and variables:

- `declare`, `typeset`, `let`, `mapfile`, `shopt`, `pushd`/`popd` (optional builtins), `local -i`
- `printf -v`, `printf %q`, `read -a`, `wait -n`, `trap ... ERR`, `test -v`, `set -o posix`
- `REPLY` for a `read` without a name, `$FUNCNAME`, `$PIPESTATUS`, `$SECONDS`, `$UID`, `$HOSTNAME`
