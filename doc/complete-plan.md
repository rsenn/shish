# Plan: user-defined completions (`complete`, `compgen`, `compopt`)

> **LOCKED** (Roman, 2026-12-24). Do not implement any task in this file until Roman unlocks it by
> name. A general "continue the tasks" does not unlock it. The task list is here so that the work can
> be picked up later without re-deriving it.

Background and the wider completion design: `TODO.md` section 20. Where the two differ, this file
wins for user-defined completions. Names of functions are used instead of line numbers. Anything
marked **verify** has not been checked against the code or a run.

## 1. Scope

A bash-compatible **subset**, so that the common `complete -W`, `complete -F` and `compgen` idioms
work. Loading the `bash-completion` package is not a goal: shish has no arrays.

Not in scope: menu cycling, colours, paging, `complete -I`, `COMP_WORDBREAKS`, the actions
`arrayvar binding disabled enabled group service shopt`.

## 2. What exists today

- `src/term/term_complete.c` does everything for TAB: finds the word, picks a source with an
  if-chain, lists and inserts. Its sources are files, directories, `$PATH`, keywords, builtins,
  functions, variables, aliases, jobs and signals.
- It is excluded from `ENABLE_LINE_EDITING=OFF` builds by a regex in `CMakeLists.txt`. `compgen` has
  to link there too, so shared code cannot stay in that file.
- Candidates are collected, then sorted and de-duplicated once. Names with control characters are
  never offered; that rule applies to user candidates as well.
- Subshells run in-process. `expand_command()` shows the full bracket one needs (section 7).

## 3. Layout

Always compiled (the engine, which TAB needs):

```
src/complete/complete_words.c      split a line into words
src/complete/complete_context.c    command word, argument number, what the word is for
src/complete/complete_add.c        add a candidate
src/complete/complete_uniq.c       sort, drop duplicates
src/complete/complete_source_*.c   one per source: file, path, variable, job, ...
src/complete/complete_default.c    context -> sources: what TAB does with no spec
src/complete.h                     the types below
```

Compiled only with a builtin (named in `needs`, section 6):

```
src/complete/complete_opts.c       parse the shared option letters; the options in progress
src/complete/complete_generate.c   spec + context -> candidates
src/complete/complete_run.c        run -F / -C in a subshell bracket
src/complete/complete_spec_add.c   complete_spec_find.c  complete_spec_remove.c
src/complete/complete_spec_save.c  complete_spec_restore.c  complete_spec_print.c
src/builtin/builtin_complete.c     builtin_compgen.c  builtin_compopt.c
```

The engine prints nothing and never touches the terminal. `term_complete.c` keeps the editor side:
call the engine, then insert, list and redraw.

```
TAB ─▶ words ─▶ context ─▶ spec? ─ yes ─▶ complete_generate ─▶ insert / list
                              └─── no ──▶ complete_default ──▶ insert / list
compgen ─▶ spec from argv ─▶ complete_generate ─▶ print
compgen --line ─▶ the TAB path above, printing instead of inserting
```

**The command word** (`complete_context`, moved from `term_complete.c`): take the text after the last
unquoted `; & | (` or backquote, skip `{ ! if then elif else while until do`; the next word is the
command. A word right after `command exec env nohup nice xargs` is a command position again, and so
is every argument of `type which hash`. A redirection target takes files whatever the command is. A
spec is looked up for the first command word, not for the word after `command` (**verify** bash).

## 4. Types

```c
/* one registered rule; strings are owned by the spec */
struct compspec {
  struct compspec* next;
  char* name;          /* command; NULL: -D; "": -E */
  char* words;         /* -W */
  char* func;          /* -F */
  char* cmd;           /* -C */
  char* filter;        /* -X */
  char* prefix;        /* -P */
  char* suffix;        /* -S */
  uint32 actions;      /* CA_* bits, from -A and the letter options */
  unsigned opts;       /* CO_* bits, from -o */
};

/* the candidates of one TAB or one compgen */
struct compl {
  arena a;             /* every name */
  char** v;
  unsigned int n, alloc;
  stralloc common;     /* longest prefix shared by all */
};

/* what is being completed */
struct complete_ctx {
  const char* line;
  size_t len, point;
  char** words;        /* unquoted words of the simple command, NULL terminated */
  int cword;           /* index of the word under the cursor */
  size_t start;        /* where that word begins in line */
  char quote;          /* open quote at the cursor: 0, ' or " */
};
```

## 5. The builtins

### `complete`

```
complete [-abcdefgjksuv] [-o opt]... [-A action]... [-F func] [-C cmd] [-W words]
         [-X filter] [-P prefix] [-S suffix] name...
complete [same options] -D | -E
complete -p [name...]
complete -r [name...]
```

| Case | Status |
|---|---|
| registered, printed or removed | 0 |
| `-p name` or `-r name` with no spec | 1 |
| unknown option, action or `-o` value; no name and no `-p -r -D -E` | 2 |

- A second `complete` for the same name replaces the spec.
- `-p` output must read back: `complete -p >f; complete -r; . ./f; complete -p` equals `f`.
- A bare `complete` is `complete -p`.

### `compgen`

```
compgen [options as for complete, without -p -r -D -E] [--] [word]
compgen --line LINE [POINT]        (debug switch: what TAB would offer, one per line)
```

| Case | Status |
|---|---|
| at least one candidate printed | 0 |
| none | 1 |
| usage error | 2 |

`word` filters by prefix. Output is sorted unless `-o nosort`. Nothing is registered. `-F` and `-C`
run as they would on TAB, with `$2` = `word` and `$1`, `$3` empty.

### `compopt`

```
compopt [-o opt] [+o opt] [-DE] [name...]
```

Changes the `opts` of registered specs. Without a name it changes the completion in progress, which
only exists while `-F` or `-C` runs. Status 1 if there is no such spec or nothing is in progress, 2
for a usage error.

### Steps

`complete`:

1. Parse with `complete_opts()`: `shell_getopt()` over `abcdefgjksuvprDEo:A:F:C:W:X:P:S:`.
2. Validate: `-g -s -G`, an unknown `-A` or `-o` value, `-p` with `-r`, or nothing to act on: usage, 2.
3. `-p`: print the named specs, or all, through `complete_spec_print()`, values single-quoted.
4. `-r`: remove the named specs, or all.
5. Else build one spec per name (`-D`: name `NULL`, `-E`: name `""`) and `complete_spec_add()`.
6. Status as in the table; every name is tried before returning.

`compgen`:

1. `--line LINE [POINT]` is matched as `argv[1]` before `shell_getopt()`, which would read it as a long
   option. It runs the TAB path and prints.
2. Else `complete_opts()` without `p r D E`; at most one operand, the word.
3. Build a spec on the stack and a `struct complete_ctx` with that word.
4. `complete_generate()`, then `complete_uniq()` unless `-o nosort`.
5. Write one candidate per line to `fd_out->w`; status 0 if any, else 1.

`compopt`:

1. Options may start with `+`: set `shell_optind = 0` and use the option string `"+o:DE"`.
   `shell_getopt()` then accepts both prefixes, and `shell_opt.prefix` tells which one it was.
2. Unknown `-o` value: 2.
3. With names or `-D -E`: set or clear the bits of each spec; a missing spec is status 1.
4. Without: change the options in progress, kept in `complete_opts.c`; none in progress is status 1.

A `-F` function that is not defined gives no candidates, silently (`-o default` then applies).

### Options

`-G` (glob pattern) is not supported: status 2.

`-A` names: `alias builtin command directory export file function hostname job keyword running
setopt signal stopped user variable helptopic`. Letters as bash: `-a` alias, `-b` builtin, `-c`
command, `-d` directory, `-e` export, `-f` file, `-g` group, `-j` job, `-k` keyword, `-s` service,
`-u` user, `-v` variable. `-g` and `-s` are rejected with status 2.

`-o` names: `default dirnames filenames noquote nosort nospace plusdirs`; `bashdefault` is accepted
and ignored.

## 6. Wiring the builtins in

Three switches, one per name, all tier `x` (off unless asked for).

1. `src/builtin/builtins.map`, three rows. The `needs` column lists what a switch cannot link
   without. A file named there is left out of every build where no naming switch is on, so it must
   **never** name an engine file or a whole directory. `tests/builtin-map.sh` requires every named
   file to exist, so **each task adds its own file to the rows when it creates the file**. The final
   rows (all paths under `../complete/`):
   - `compgen`: `complete_opts.c complete_generate.c complete_run.c`
   - `complete`: `complete_opts.c complete_generate.c complete_run.c` and the six `complete_spec_*.c`
   - `compopt`: `complete_opts.c` and the six `complete_spec_*.c`

   `complete_spec_print.c` calls nothing outside the list, so `compopt` carrying it costs only size.
   `compopt` must link alone: the options in progress live in `complete_opts.c`, not in the runner.
2. `src/builtin/builtin_table.c`: three **sibling** `#if BUILTIN_...` blocks, never nested
   (`tests/builtin-map.sh` fails otherwise), each row `B_DEFAULT` with its usage and help text.
3. `src/builtin.h`: `builtin_complete()`, `builtin_compgen()`, `builtin_compopt()` and the three
   `help_*` strings.
4. CMake: `src/complete/*.c` is picked up by the `src/*/*.c` glob. Nothing else unless a file must be
   dropped for a platform (`-C` without `fork`: guard with `#ifdef HAVE_FORK`, not the file list).
5. Autotools: `src/complete/Makefile.in` (model: `src/source/Makefile.in`, which filters its modules
   through `BUILTIN_OFF`), the directory in `configure.ac`'s `AC_CONFIG_FILES` and in `SUBDIRS` of
   `src/Makefile.in`, `complete.h` in its `HEADERS`.
6. Indexes: `src/INDEX.md`, `INDEX.md`; user docs in `doc/builtins.md`.
7. Callers outside `src/builtin/` guard with `#if BUILTIN_COMPLETE`: the TAB dispatch and the
   subshell snapshot.

Each switch must link on its own:
`sh tests/builtin-matrix.sh complete compgen compopt`.

## 7. Running `-F` from the editor

The risky part. The function runs **as a subshell**, using the same bracket as `expand_command()`:
variables, options, traps, functions, aliases, cwd, descriptors and `exit` are then restored without
a list of our own.

Consequence, to document: a completion function cannot keep a cache or load further specs, because
what it sets is gone afterwards.

Order of work in `complete_run()`:

```
save term_reading, job_bgpid; term_reading = 0
fdstack_push, fd_state_save
fd 0 <- /dev/null, fd 1 <- /dev/null, fd 2 <- /dev/null   (fd_push + fd_open)
vartab_push, sh_push, exec_functions_save, alias_scan_save, trap_snapshot_save
sh->opts.errexit = nounset = xtrace = 0          compgen returns 1 on no match
set COMP_LINE COMP_POINT COMP_CWORD COMP_WORDS COMP_TYPE=9 COMP_KEY=9
eval_push(E_ROOT), jump = 1, sh_subshell++, sh_sigmode_subshell()
enable ISIG only (see below)
exec_command() with a function struct and argv {func, cmd, word, previous word}
read COMPREPLY                                   before vartab_pop() drops it
restore the terminal attributes, unwind in reverse order, restore term_reading and job_bgpid
```

- **Call with an argv**, never a built command string: nothing the user typed is parsed.
- **`$?`** lives in `struct env`, so `sh_pop()` restores it. Do not copy `expand_command()`'s
  `sh->exitcode = ret`.
- **Ctrl-C.** The editor runs with `ISIG` off, so the key does nothing while a function runs. Turn on
  only `ISIG` for the call, with `VQUIT` and `VSUSP` disabled (`_POSIX_VDISABLE`), and put the saved
  attributes back. Do not use `term_restore()`: it restores echo too and resets `SIGWINCH`.
- **Unwinding.** The interrupt unwinds as an `exit` to the nearest `E_ROOT` frame with `jump` set,
  which is the runner's own. It clears the pending jump **and `sh_async_exit`**, and does not call
  `sh_raise_exit()` again, unlike `expand_command()`. A pty test must show the shell survives.
- **Signals.** Call neither `sh_sigmode_child()` (it resets `QUIT` to the default in the shell itself)
  nor `sh_sigmode_subshell()`, which only undoes the former's effect on `INT`. **Verify** that
  programs started by the function still get default dispositions.
- **Bracket.** As in `expand_command()`, also `expand_cmdsub_depth` where it applies and
  `job_discard(sh_subshell)` after leaving.
- **`$( )` inside the function.** `COMPREPLY=$(compgen ...)` goes through `expand_command()`, which
  has the open bug `ctrl-c-kills-shell-in-substitution`. Fix it first (C11).
- **Traps.** With `trap ... INT` set, `trap_interrupt()` only marks the trap; **verify** what a
  looping function does then, and abort it either way.

`COMP_WORDS` is newline separated (no arrays). `COMPREPLY` is read as newline separated; empty or
unset means no candidates.

## 8. Registry and subshells

A singly linked list of `struct compspec`. Save it the way `alias_scan_save()` does: the originals
are set aside and the subshell works on copies, which `restore` frees. The spec TAB is using then
survives whatever `-F` does with `complete`. `complete` inside `( )` or `$( )` must not leak, so the
registry is saved and restored with the functions: add `void* specs;` to `struct func_snapshot` and
call `complete_spec_save()` / `complete_spec_restore()` in `exec_functions_save()` /
`exec_functions_restore()`, next to the `hash` maps. That covers `( )`, `$( )` and the fork-less
pipeline.

The options changed by `compopt` during a completion are a separate C global, not part of the
registry, so the subshell bracket does not undo them.

## 9. Generating candidates

Order, as bash: actions, `-W`, `-F`/`-C`, then `-X`, then `-P`/`-S`; `-o plusdirs` adds
directories; `-o default` or `dirnames` apply only when nothing else matched.

- **Actions** call the engine sources that TAB already uses. `job`, `running`, `stopped` must walk
  `job_list` for jobs with `level <= sh_subshell`: `job_first()` matches the level exactly, so inside
  `$( )` it would list nothing.
- **`-W`**: split at `$IFS`; **no further expansion** in the first version (see section 12).
- **`-X`**: `path_fnmatch()`; a leading `!` inverts; `&` stands for the typed word.
- **`user`**, **`hostname`**: `getpwent()` and `/etc/hosts`; compiled out where missing (WASI, static
  builds that would pull in NSS: **verify** size).

## 10. TAB dispatch

First match wins: a spec for the command word, then for its basename, then `-E` (empty line), then
`-D`, then the built-in behaviour of `term_complete.c`. The built-in if-chain stays as it is; it is
not turned into specs. With no registry compiled in or an empty one, TAB behaves exactly as today.

`-o filenames` turns on the escaping and the trailing `/`; `-o nospace` suppresses the space;
`-o noquote` inserts raw.

## 11. Tasks

One commit each, in this order. Every task: full `ctest` (only the four known `posix` failures),
`size` before and after in the `ChangeLog` entry, this file updated. Sizes are estimates of text
growth on x86_64 `MinSizeRel`.

| # | Task | Files | Done when | Out of scope | Needs | Budget |
|---|---|---|---|---|---|---|
| C1 | `struct compl` in place: the add, uniq and source functions of `term_complete.c` take it | `term_complete.c` | `tests/term-complete.sh` green and unchanged | moving files | - | <= 0 |
| C2 | Move engine, context selection and sources to `src/complete/`; no behaviour change | `src/complete/`, `complete.h`, `term_complete.c`, `CMakeLists.txt` regex, autotools | term tests unchanged; `ENABLE_LINE_EDITING=OFF` builds | any new feature | C1 | <= 0 |
| C3 | `complete_words()`: quotes, escapes, operators, `$( )` depth; fills `struct complete_ctx`; TAB uses it | `complete_words.c`, `complete_context.c` | term tests green; new cases for `a;b`, `$(x \|`, `x>f` | parsing via `src/parse` | C2 | 0.6 KB |
| C4 | Build wiring: three map rows and three stub builtins printing usage | section 6, without the later files in `needs` | `builtin-map.sh` and `builtin-matrix.sh` green; default build size unchanged | behaviour | C2 | 0 by default |
| C5 | Extract the subshell bracket of `expand_command()` into enter/leave functions; the signal-mode calls and `sh->exitcode = ret` stay with the caller | `src/eval/`, `expand_command.c` | suite green, size not larger | using it elsewhere | - | 0.1 KB |
| C6 | Registry: add, find, remove, save, restore | `complete_spec_*.c`, `exec_search.c`, `exec.h`, map rows | builds; observed by C9 | printing | C4 | 0.5 KB |
| C7 | Generator for `-A -W -X -P -S` | `complete_generate.c`, `complete_opts.c`, map rows | cases through C8 | `-F -C`, `-o` | C3, C4 | 1.5 KB |
| C8 | `compgen`, including `--line` | `builtin_compgen.c` | `tests/complete.sh`: one row per action and option, statuses 0 1 2 | registry | C7 | 0.6 KB |
| C9 | `complete` with `-p` and `-r` | `builtin_complete.c`, `complete_spec_print.c`, map rows | round trip of section 5; statuses; a spec made in `( )` or `$( )` is gone after it | TAB | C6, C7 | 1.0 KB |
| C10 | TAB consults the registry; `-o` options | `term_complete.c` | pty cases: `-W`, `-D`, `-E`, `nospace`, `filenames`; old cases unchanged | functions | C3, C9 | 0.5 KB |
| C11 | Fix `ctrl-c-kills-shell-in-substitution` (`SHISH-FIXES.md` T10) | `expand_command.c` | its repro in `BUGS`; pty: Ctrl-C during `x=$(sleep 2)` | other Ctrl-C bugs | C5 | 0 KB |
| C12 | `-F` runner (section 7, without the Ctrl-C part) | `complete_run.c`, map rows | cases: `COMP_*`, `COMPREPLY=$(compgen -W ...)`, undefined function, `$?` kept, `exit` keeps the shell, variables do not leak, stderr leaves the line intact | interrupt | C5, C10 | 0.8 KB |
| C13 | Ctrl-C during `-F` | `complete_run.c` | pty: Ctrl-C ends `while :; do :; done`, `sleep 30` and `x=$(sleep 30)` in the function; the shell answers | timeouts | C11, C12 | 0.2 KB |
| C14 | `compopt` | `builtin_compopt.c` | cases inside and outside a completion, `-o` and `+o` | - | C10, C12 | 0.3 KB |
| C15 | `-C` (skipped without `fork`) | `complete_run.c` | pty case; WASI build links and reports once | - | C12 | 0.3 KB |
| C16 | Help texts, `doc/builtins.md`, deviations, measured total | docs | `help complete`; size table in this file | - | all | help strings |

About 6 KB of text with all three switches on. The default build must not grow by more than what C1
to C3 cost.

### Deviations from bash, to document

No `-G`; no arrays (`COMP_WORDS`, `COMPREPLY` are newline separated); `-F` runs in a subshell; `-W` is not
expanded again; no `complete -I`; candidates with control characters are dropped.

## 12. Decide at unlock

1. **`-W` expansion.** bash expands the list a second time, so `compgen -W "$(ls)"` can run a file
   name. Recommended: split at `$IFS` only.
2. **Isolation or lazy loading.** A subshell is safe but forbids `complete -D -F _loader`.
   Recommended: subshell; add an explicit loader later if wanted.
3. **Is `-C` wanted?** It is the only part that needs `fork`. Recommended: leave out C15 until
   someone asks.
4. **Tier.** `x` keeps the default binary unchanged; moving to `d` costs the measured 6 KB.
