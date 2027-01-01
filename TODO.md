# TODO / Roadmap

Open work only. Done work lives in `git log` and `fixes/*.patch`; confirmed defects with repro steps are in
`BUGS`; how things work is in `doc/`. The sections are in the order to implement them, the path of least
complication: finish what is nearly done, then small independent fixes, then the infrastructure that later work
stands on, then the large plans. The numbers below are section numbers.

**Design metrics** for every change (also in `CLAUDE.md`): binary size, lines of code and complexity, memory
fragmentation, execution time.

| # | Section | Why here |
|---|---|---|
| 0 | Next release (0.11): what gates it | blockers and the facts the release notes must state |
| 1 | Conformance: what is left of Stages 1-2 | the main quest: `tests/posix` is the measurable target |
| 2-3 | Design decisions, `BUGS` map | decide before touching the affected code |
| 4 | Memory safety gate | every later change is checked under ASan+UBSan |
| 5 | Finish the per-builtin switches | almost done; leaves a clean base |
| 6-7 | In-process scope helper, trace leftovers | small, independent, no new modules |
| 8-10 | `sed`/`awk`, `cp`/`mv`, regex engine | feature gaps inside existing builtins |
| 11 | Applet mode | small, needs only the builtin map |
| 12 | Directory work: what is left (`lib/dirlist`, `lib/walk` are done) | `du` and `chown`/`chgrp` on the walker, glob on `dirlist`, hardening, Windows |
| 13 | `lib/arena.h` in `src/` | leaf call sites first; needs the `stralloc` freeze helper |
| 14 | Optional alias/history/job control | medium, module splits |
| 15 | Binary size | independent, measurable |
| 18 | AST arena | parser-wide; `narg.stra` is already gone (the wordlist port is done, see `git log`) |
| 19-21 | Filter chaining, tab completion, vi mode | interactive and pipeline features |
| 22 | Also open (WASI, editor) | WASI: interactive page plan (xterm.js + WASI shim) |
| 23-25 | More utilities | wait for the builtin switches |
| 26 | UTF-8 | largest, optional, touches everything |
| 27 | Variable table and `exec_hash` PATH check | independent and measurable; pays off most before 18 (AST arena) |

**Non-goal, decided 2026-09-02:** bash's `var+=value` append-assignment (not in POSIX; `x=a; x+=b` parses
`x+=b` as a command name). It is why libtool's `ltmain.sh` cannot run under shish; libtool-generated scripts are
not a target. Do not add `+=`, not even as an opt-in flag, unless that changes.

---

## Work queue (2026-12-31): POSIX.1-2008/2017 gaps

List and repros: `doc/posix-gaps.md`, `BUGS`. Task files for a phalanx run: `handoff/posix-2008/` (untracked).
Each ends with BUGS entry removed, `fixes/NN`, a `tests/fixed.sh` case, ChangeLog.

1. [x] P1 `BUGS: assignment-prefix-order`: an assignment sees the earlier ones of the same command.
2. [x] P2 `BUGS: wait-all-returns-job-status`: wait without operands returns 0.
3. [x] P3 `BUGS: readonly-p-format`: readonly -p prints 'readonly NAME="value"'.
4. [x] P4 `BUGS: nounset-bang`: $! is an error under set -u when no background job was started.
5. [x] P5 `BUGS: arith-octal-bad-digit`: $((08)) is an error.
6. [x] P6 `BUGS: arith-comma-operator-missing`: the comma operator in $((...)).
7. [x] P7 `BUGS: param-word-escaped-brace`: a backslash before } in a ${} word is removed.
8. [x] P8 `BUGS: lt-gt-in-param-word`: < and > at the start of a ${} word are literal.
9. [x] P9 `BUGS: arith-or-subshell-no-fallback`: $((cmd) | cmd) is a command substitution.
10. [x] P10 `BUGS: multibyte-chars`: ${#x} counts characters in a UTF-8 locale.
11. [x] P11 `BUGS: multibyte-chars`: ? and # % trimming work on characters in a UTF-8 locale.
12. [x] P12 `BUGS: wait-background-pipeline-trap`: kill $! of a background pipeline reaches its last stage.
13. [ ] Not in the run, needs a design decision: `$(...)` parsed when expanded (`BUGS:
    alias-substitution-in-command-substitution`, `input-not-read-line-wise`; item 2 of the 2026-12-09 queue).

## Work queue (2026-12-31): POSIX.1-2024 gaps

List and repros: `doc/posix-gaps.md`, `BUGS`. Task files for a phalanx run: `handoff/posix-2024/` (untracked).
Run after or before the 2008/2017 run, never at the same time (one checkout).

1. [x] E1 `BUGS: declaration-tilde`: tilde expansion in export/readonly assignments.
2. [x] E2 `BUGS: command-declaration-splits`: `command export y=$v` does not split (needs E1).
3. [x] E3 `BUGS: trap-p-defaults`: trap -p prints conditions with the default action.
4. [x] E4 `BUGS: dot-double-dash`: `.` accepts `--`.
5. [x] E5 `BUGS: hash-2024`: PATH clears the list; functions are not listed.
6. [x] E6 `BUGS: printf-numbered-args`: `%n$` in printf.
7. [ ] Not in the run: `{name}>file`, optional in 2024.

## Work queue (2026-12-31): sed -u

Task file for a phalanx run: `handoff/sed-unbuffered/` (untracked). Sent when the 2024 run ends (approved).

1. [x] U1 sed builtin: -u/--unbuffered; output is flushed before a read that waits.
2. [ ] Not in the run: less input read-ahead under -u (`sed 1q` consumes line 2).

## Work queue (session 2026-12-09)

Taken in this order; each ends with BUGS entry removed, `fixes/NN`, a `tests/fixed.sh` case, ChangeLog.

2. [ ] PARTLY DONE: `:548` (`fixes/430`) and `:430` are fixed; open is `BUGS:
   alias-substitution-in-command-substitution` (`:576`), which needs `$(...)` parsed when expanded.
4. [ ] NEW, not started: **web demo** (interactive shish on a page with xterm.js): section 22, "Web demo"; design in `doc/wasm.md`.

## Work queue (2026-12-24): libtool under shish

2. [ ] SHELVED: `name+=word`, only if something really needs it (`doc/append-assign.md`).
3. [ ] Found on the way: `name-with-dash-is-an-assignment` is fixed (`fixes/517`); not started: `BUGS:
   export-argument-is-field-split`.

## Follow-ups of the parse-loop refactor (2026-12-24)

Done: `parse_more()`/`parse_end()`, `source_file()`, `shutil_parse()` (`fixes/508-511`), the syntax-error follow-ups (`fixes/523-525`, `528`, `530`), LTO for `shish-reactor`. Open:

1. [ ] Optional, not wanted so far: one formatter loop for `shformat` and `shutil_format_n`; one input selector
   (string, file, stdin) for `sh.c`, `shparse` and `shformat`.

## Follow-ups of `trap ... EXEC` and the `hash` map (implemented 2026-12-23; `command` and the subshell snapshot: `fixes/531`)

- no separate build switch: both live under `BUILTIN_TRAP` / `BUILTIN_HASH`.
- [ ] the `EXEC` handler cannot see the command's type; add `$EXEC_TYPE` if the harness needs it.

## Agent tool calls: what does a script change? (idea 2027-01-01, nothing implemented)

Two uses in agentic coding:

- decide whether a shell tool call modifies files;
- translate it into `write`, `edit` and patch calls.

Builtins only does not make a script statically decidable (`for f in $(cat list); do rm "$f"; done`). Running it
with all writes diverted is deterministic, unless it reads the time, `$RANDOM`, `$$`, the network or racing jobs.

Decided (user): run the script in the WASI build under a WebAssembly runtime. Every file access crosses the WASI
imports, so the host keeps the modified files in memory and the shell needs no change:

- No programs can run, so builtins only comes for free. Configure `-DBUILTINS=all`; a missing command fails with
  "No such file or directory", which means "unknown".
- No fork: the pipelines that fork natively run and write their files (tried with wasmer, `shish.wasm`). `&` fails
  with "fork failed", which also means "unknown".
- `web/wasi-host.js` already has an in-memory VFS (`createVfs`, `snapshot()`).
- WASI preview 1 has no `chmod` or `chown`, so mode and owner changes cannot be captured.

Done: `tools/dryrun.js` (WASI build over a `vfs.js` overlay; changes as write/edit/delete; `tests/dryrun.sh`).
Open:

- [ ] `-DBUILTINS=all` does not configure for WASI (the lzo2 dependency fails), so no `tar` or `compress`.
- [ ] `/tmp` starts empty: a script that reads or tests a file of the host's `/tmp` gets a wrong answer, not
  "unknown".
- [ ] Each call starts a new shell: `cd` and variables do not carry over.
- [ ] Static check for potential writes, its own script (it needs `shparse`): see below.

### maywrite: is a script provably read-only? (planned 2027-01-01, not started)

Design, tables and rules: `doc/maywrite.md`. `phalanx` asks its approval question already (e22a483)
with a blocklist of its own; this replaces that as the gate for "ALWAYS when read-only". In order:

1. [ ] `tools/maywrite/analyze.js` + `tools/maywrite.js`: tree walk, redirections, assignments,
   functions, unknown kind or parse error = `may-write`; only the "never write" commands.
   Verify: `tests/maywrite.sh`, one case per redirect flag and per node kind that holds a command
   (`$()`, backquotes, `<()`, here-doc body, `${x:-$()}`, `$(())`, `case` subject and pattern, `trap`).
2. [ ] `tools/maywrite/commands.js`: the other classes, then the "by argument" rules one command at a
   time. Verify: for each, a read-only and a writing case, long-option abbreviation, `$x` and `*`.
3. [ ] Every name in `src/builtin/builtins.map` is in a class. Verify: the test reads the map and fails
   for a new builtin.
4. [ ] Check for missed writes: run every corpus script judged `read-only` under a real shell on a copy
   and under `dryrun.js`; the tree stays as it was. Also under bash, for the parser differences.
5. [ ] Install like `dryrun.js` (`CMakeLists.txt`, `share/shish/tools`), `tools/INDEX.md`, `ChangeLog`,
   then tell the `phalanx` session.

Rules agreed: two layers (can it write / what does it write), deterministic, in `tools/` here, policy
stays in `phalanx`. Use `quickjs-scripting` and `comment-style`. Later: a WASI `shparse`, so no
installed binary is needed.

## In design: file-access interception and virtual fds for the harness prompt (2026-12-23)

Decided (user): functions defined at the harness prompt go to the harness's own list (the script cannot see
them); variables and `set -o` persist for the script; persistent redirects are not needed.

Idea (user), not implemented: every open of a path matching a pattern, made by shish's own I/O (redirections and
in-process builtins: `sed -i`, `cp`, `mv`, `awk`, `touch`, ...; not external programs), is caught. Set up from the
prompt by a harness-only builtin (`intercept PATTERN [r|w|rw] FD`) or `trap 'script' IO`. The caught fd is a
virtual device in the fdtable with one of three backends: the real file, a simulation, or a sinkhole
(/dev/null drain); open/read/write/seek/close are traced and logged, and a filter function may allow, deny or
rewrite an event. Like a virtual inotify.

Survey (2026-12-23): opens are not centralised. `fdtable_open*` and `fd_open` serve redirections, but builtins
(`builtin_touch`, `builtin_chmod`, `builtin_find`, `filter_open*`, `arc_*`, `sh_source`, ...) call libc `open()`
directly. A real hook needs every one of them moved behind one `sh_open()` first; that is the first stage.

Plan (stages, each shippable):
3. [ ] backends: real / sink / simulated, and the virtual fd with read/write/seek/close events. Written up in
   `doc/file-interception.md` (design, steps, tests, open questions).

Open (ask before implementing):
Decided (user): events are queued and sent at the next prompt; a pattern matches the path as given; `.`/`source`
are allowed at the prompt (done). Still open: order and removal of several patterns.

## 0. Next release (0.11): what gates it

Checked 2026-10-17 against `v0.10.0` (36 commits, 531 files); the procedure is the `release-management` skill.

**Blockers (fix before tagging)**
1. **Re-measure the published size figures** (`-Os` itself is fixed, `fixes/408`): `README.md` and the site say
   "197 KB" and "184 KB of WebAssembly" (`grep -rn '197 KB'`), do not copy them, and run the full `ctest` on a
   `MinSizeRel` build, since the flags (`-fno-jump-tables`, `-fmerge-all-constants`, `-Wl,-z,norelro`) were never in
   a release.
2. [ ] **Windows:** `shish.exe` links since `fixes/409` and runs under wine (`WINEPATH=/usr/x86_64-w64-mingw32/lib`;
   `echo`, `$((...))`, the wide `glob()` on `/usr/*`). 0.10 shipped no Windows artifact (no toolchain); one is possible
   now. Still untested: the `;`-separated `PATH` and the `lib/path` changes, and the test suite on wine
   (the whole-tree mingw `cmake --build` builds `date_test` now).
3. [ ] **Version and notes:** `PACKAGE_VERSION 0.10` (`CMakeLists.txt:8`), `AC_INIT` (`configure.ac:8`), a `ChangeLog` entry.
   The working tree is dirty (uncommitted `src/filter/filter_*.c` and untracked build litter): commit first, because
   `sync.sh` publishes the working tree.
4. [ ] **Builds that only ever worked at 0.10:** musl (a missing `#include` shows only there), the `nocompress` flavour,
   Emscripten and WASI (the `HAVE_GLOB` probe passes in both, so the unconditional `glob()` call is fine there). Run
   `sh tests/builtin-matrix.sh` once in full (section 5: never done).

**State the notes must give (measured with `build/x86_64-linux-gnu`, Release, 2026-10-17)**
- `ctest`: 42 of 195 fail (`DO_PTY_TESTS=ON`): 33 are the `sig*3/4/7/8-p`, `sigurg`, `kill4-p`, `bg-p` files that run
  under `pty-run` (Phase 6 below: 10 of 44 pass), 9 are `fixed.sh`, `alias-p`, `async-p`, `grouping-p`, `input-p`,
  `option-p`, `param-p`, `quote-p`, `simple-p` (a serial `ctest` takes about 25 minutes).
- `tests/fixed.sh`: 5 assertions fail, the same count as at 0.10 (`bg` on a job never stopped; reprinting a nested and a plain
  backquote substitution; the job-start banner under `-m`; the redirection group).
- Intentional: `simple-p:172`, `option-p:121`. Known: `alias-p` (3), `input-p:89`, `async-p:27` (8/9 at
  v0.10.0 as well; the section 1 table does not list it), the `*3/*4/*7/*8` signal files and `kill4-p`/`bg-p` need a terminal.
- Timing-dependent, not regressions: `param-p:452` and `grouping-p:34` fail in the Release dev build but pass in a
  `MinSizeRel` build and at v0.10.0; run them alone before judging.
- Update 2026-12-23: `tests/fixed.sh` passes, and so do `alias-p:430` and `grouping-p`; the known `posix` failures are
  `alias-p:576`, `input-p:89` and the intentional two.
- Known gaps carried over: `fc`, vi mode switch, `set -b`, `+=`, `<(...)`, `ls -l` column widths (`BUGS`).

**What is new since 0.10** (for the notes; each is in `git log`, `fixes/405-407` or `doc/`)
- long options and `--help` for every builtin, exit status 2 for a bad option (`doc/getopt-long.md`);
  `date -d/-r/-I/-R`, `ls --color`, `find` with a leading expression and actions;
- `lib/path` rewrite: `path_resolve`, `PATH`/`CDPATH` list functions (empty element is the current directory; `;`
  separates on every host), `cp`/`ln` use `path_basename` (`doc/path-lib.md`);
- Windows `glob()` is wide and returns UTF-8; `lib/utf8` gains `u8tou16`;
- AST serializer to JSON, JSON5 and NDJSON (`src/ast/`, `doc/ast-serialization.md`);
- `local` with no operand prints the function's locals; `src/debug*` is gone (`SHISH_TRACE` only).

---

## 1. Conformance: what is left of Stages 1-2

The measurable target is `tests/posix`; how to run it is in `doc/conformance.md`.

### Where it stands (2026-10-17)

Failing cases per file, everything except the `sig*` family (`async-p` 8/9 is new in this list, it failed at
v0.10.0 too; the full `ctest` run has 42 failing tests, see section 0). These counts are from 2026-10-03 and were
not re-run file by file; `param-p` and `grouping-p` pass in a `MinSizeRel` build (timing):

```
3 alias-p  62/65    0 param-p 54/54    0 quote-p 35/35    0 case-p 52/52
1 input-p  10/11    1 option-p 74/75   1 simple-p 33/34
```

- `option-p:121` and `simple-p:172` fail on purpose (`BUGS: posix-suite-intentional-deviations`).
- Every runnable `sig*-p` file passes 180/180. The `*3/4/7/8` files, `sigstop`, `sigtstp`,
  `sigttin`, `sigttou` and six others (`bg fg job kill4 testtty wait`) skip themselves: they
  need a controlling terminal.
- **Do not trust a signal-file number from a busy machine.** The same binary scored
  `sigterm1-p` 36/180 in one run and 177/180 in the next; measure on an otherwise idle
  machine and re-measure before concluding anything
  (`BUGS: signal-tests-vary-with-machine-load`).

### How to measure

Moved to `doc/conformance.md` ("Running the suites", "What a family is failing on", "Tests that need a terminal"). Every phase below ends the same way: rerun
the named files, update the table above, remove the closed `BUGS` entry, add `fixes/NN` + a case in
`tests/fixed.sh`.

---

### Phase 3 [Stage 2: builtins/utilities]

1. `alias` (63/65) - the 2 left are in `BUGS: alias-substitution-remaining-cases`.
2. [ ] **`set`** - `-b` is accepted and shown in `$-` but has no effect (`BUGS: set-notify-no-effect`);
   `-v` echoes every line read, also from `.` and eval (`fixes/400`); `nolog`, `vi` are accepted
   but do nothing (`BUGS: set-o-nolog-vi-has-no-effect`, `set-histexpand-unimplemented`); `ignoreeof` works (`fixes/397`).

---

### Phase 4/5 [Stage 1: language] - what is left

1. `input-p` (10/11) and `simple-p:172`/`option-p:121`: see `BUGS` (the latter two fail on purpose).

---

### Phase 6 [Stage 1+2] - what is not being measured at all

1. [ ] **The `%REQUIRETTY%` files** (44: the `sigttin`/`sigttou`/`sigtstp`/`sigstop` `*3-p`/`*7-p`/`*8-p`
   combos, `kill4-p`, `bg-p`/`fg-p`/`job-p`, `testtty-p`, `wait-p`) need a real controlling terminal.
   `-DDO_PTY_TESTS=ON` runs them under `tests/pty-run.c` (a single-file POSIX-`pty` wrapper):
   **10/44 pass**, 34 fail. Some are ordinary conformance gaps (`sigcont3-p`'s 3 output
   mismatches), but most `*3-p`/`*7-p`/`*8-p` combos plus `wait-p`/`kill4-p` hang until the 60s
   `pty-run` alarm - a real job-control defect, since their `kill`-driven `*4-p` siblings pass in
   1-2s. One case is traced: `BUGS: wait-interrupted-by-trap-hangs`; the rest need per-case
   bisection (`BUGS: job-control-real-terminal-hangs-vs-kill-driven-ok`). Re-run: `doc/conformance.md`, "Tests that need a terminal".
2. **`tests/yash` (119 files) is off by default**: only `while-y` hangs now (empty loop body, needs
   a POSIX mode; `BUGS: yash-suite-other-hangs`); `arith-y` finishes in ~5s.
3. `grouping-p.tst:34` is flaky (2 of 12 runs): a race between a subshell's background writer and
   the FIFO read after it (`BUGS: grouping-p-tst-flaky`).
4. [ ] The harness leaves `tests/posix/tmp.NNNNN/` behind on every hard failure. Clean them up and
   make the harness remove its own.
5. [ ] `tests/fixed.sh` on a default build and with every builtin: the optional-builtin assertions are skipped by
   `have NAME` now (`fixes/390`; default build 3 failures, all builtins 5). Still open:
   `BUGS: fixed-sh-remaining-failures-after-sigchld-fix`, `fixed-sh-fails-under-non-mmap-build`.

---

## 2. Findings that need a design decision (not fixed, see `BUGS`)

- [ ] **`sed N` on the last line** discards the pattern space (POSIX; `tests/builtin-sed.sh` pins it), GNU prints it
  unless `POSIXLY_CORRECT`. `sed N file` on an odd line count therefore differs. Missing GNU sed features found by
  comparing against GNU: `-s`, `-z`, `--posix`, `-u`, `R`, `F`, `e`.

- [ ] **Filter builtins against GNU** (differential run, 2026-10): still different are `cat -n` (spaces; GNU uses a
  tab; `tests/builtin-cat.sh` pins the spaces), `cut --complement`, `grep -b`, `sed -s`, and `grep -w`
  does not retry a shorter match at the same start as GNU does. `sort` orders by bytes (C locale), GNU by the
  locale's collation. Long options exist (`shell_getopt_long`, `doc/getopt-long.md`); `cut` has no `--complement`
  entry in its table yet.

- `command -v echo` prints `/usr/bin/echo` and `command -V echo` says "regular built-in (path)"; dash and
  bash print just `echo` / "is a shell builtin". POSIX allows either for a regular built-in.

- `input-p:89`: `x=$(alias false=:\nfalse)` needs `$(...)` parsed line by line while it runs; shish (like
  dash, which also gives status 1) parses the whole substitution first, so the alias is not seen.

- [ ] `while-y.tst` hang: `while echo x; do done` (empty body) is accepted and loops forever; that is the
  case under `posix="true"` in the suite, where a syntax error is expected. `parse_loop()` takes an
  empty `compound_list` on purpose (the non-POSIX cases `while do break; done` and `while ...;do done`
  pass), and shish has no POSIX mode to switch it. Fixing the hang means adding that mode (or
  rejecting empty lists for `sh`/`set -o posix`); the suite also checks yash's exact messages.

---

## 4. Memory safety [ongoing] - ASan+UBSan as a recurring gate

A build that has to be run frequently (every fix in Stages 1-2, not just periodically) so a
language/builtin fix doesn't trade a conformance failure for a corruption bug:

```sh
cmake -B build/asan -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_C_FLAGS="-fsanitize=address,undefined"
cmake --build build/asan
(cd build/asan && ASAN_OPTIONS=detect_leaks=0 ctest)    # ASan/UBSan abort = immediate hard failure
```

Triaged (no longer in `BUGS`):

1. Leak reports at exit are the process-lifetime state: installed functions and their parse trees
   (`eval_function`, `builtin_source`, `builtin_eval`), trap strings, the `$PATH` hash. They are held on
   purpose; run `ctest` with `ASAN_OPTIONS=detect_leaks=0`. Real leaks found by the same run are fixed
   (`read`'s line buffer, `case` word/pattern across `break`/`continue`/`return`).
2. `buffer_op_proto` is matched exactly by the library wrappers; the two stragglers in `lib/buffer/` are fixed.
3. [ ] **section 6 below**: the repeated per-scope saves are a corruption risk whenever a new
   in-process scope is added.

---

Part A (one name-to-file map, `src/builtin/builtins.map`, drift guard `tests/builtin-map.sh`) is done and
documented in `doc/optional-subsystems.md` ("What was done"); it is no longer listed here.

## 5. Finish the per-builtin switches (Part B, almost done)

**Done:** every file under `src/builtin/` that the map names is wrapped in `#if BUILTIN_A || BUILTIN_B`
(the switches whose line names it as source or in `needs`; generated from the map, `keep` files and
files that already had guards excepted). With every switch off each file compiles to an empty object.
Shared files with per-name guards inside: `dirs`/`popd`/`pushd`, `cp`/`mv`, `break`/`continue`,
`test`/`[` (`[` is `macro=LBRACKET` in the map). `-Wundef` for `src/builtin/` is not enabled: it
gives 166 warnings from `LINK_STATIC`, `WINDOWS_NATIVE` and `USE_SYSTEM_REGEX` in `lib/` and
none from `BUILTIN_*`; `tests/builtin-map.sh` checks every `BUILTIN_<NAME>` under `src/` against
the map instead. The matrix is not a CTest case; run `sh tests/builtin-matrix.sh [name ...]` after
touching a builtin, and `WITHOUT="test" sh tests/builtin-matrix.sh '['` for a tier m sibling on its own.

**Decided, not planned:** `builtin_digest.c` stays one switch (`BUILTIN_DIGEST`) for its eight names.
It is table-driven (`digest_algos[]`), and the switch also gates the hash-library download in
`cmake/Digest.cmake`; splitting it would touch CMake, `configure.ac` and the tests for no gain.
`compress` and `uncompress` are table-driven over libarchive the same way and stay family switches.

**Left to do:** run the full `tests/builtin-matrix.sh` (one build per builtin name; it configures the minimal
set plus one extra and checks that `shish -c 'type NAME'` works) and the ASan/UBSan gate on the result; then
`-Wundef` for `src/builtin/` once the 166 warnings from `lib/` are cleaned.

---

## 6. One helper for an in-process scope's saves

- [ ] One helper for the saves of an in-process scope (below).

`(...)` (`eval_subshell()`) and `$(...)` (`expand_command()`) run in this process, and
each repeats the same saves around its body: `fdstack_push`, `fd_state_save`/`restore`
(which also journals fds owned outside the scope), `vartab_push`, `sh_push`,
`exec_functions_save`, `trap_snapshot_save`, plus `sh_sigmode_child()` and the job level.
`eval_pipeline()`'s in-process stages repeat a subset. A new in-process scope has to
copy all of them in the right order, and a missed one is a corruption bug.

Do: one `scope_enter()`/`scope_leave()` pair (a struct holding the six saves) used by
all of them, with the `jmpret` handling (`exit` from a real-signal trap re-runs
`sh_exit()`) in one place instead of three. Gate: `tests/fixed.sh`, the posix files and
the ASan build unchanged.

Known limitation: a foreground child that signals the shell by its literal pid inside a
scope is taken to mean "the subshell" (default action); bash sends it to the parent, whose
trap runs afterwards. The two cannot be told apart without separate processes.

---

## 7. Evaluator trace (`SHISH_TRACE`): what is left

- [ ] `SHISH_TRACE` leftovers (below).

The trace layer is complete (`doc/debug-output.md`, `CLAUDE.md` "Debugging with TRACE()").

Open:

- **`SHISH_TRACE` is read from the process environment once**, at the first event; an
  `export SHISH_TRACE=...` inside a running script is not seen. Reading it through `var_get` would
  fix that but touches every event's startup path.
- **Autotools:** works in-tree only (`./autogen.sh && ./configure --enable-debug CPPFLAGS=...`, serial
  `make`). The `src/*/Makefile.in` `MODULES` lists are
  hand-maintained and drift.
- `var.import` is not traced on purpose (one line per environment variable; `var.export` reports the
  count).

---

## 8. `sed` and `awk`: what is left

Both are `EXTRA_BUILTINS` (off by default) on the shared engines `text/sed/`, `text/awk/` and
`text/dfa/` (`dfa_replace`/`dfa_repl`), `lib/arena` and `lib/hashmap`; tests `tests/builtin-sed.sh`,
`tests/builtin-awk.sh`. Checked against the build on 2026-10-06; everything not listed here works
(`0,/re/`, `first~step`, `q`/`Q` exit codes, `z`, `M` and `I` flags, `y` escapes, `l N`, `T`).

- [ ] **`sed`:** `-i`, `-s`, `-z`, `addr,+N` (reports "invalid address"), `e F W R`, and `--posix`, `-u`
  (`--expression=`, `--quiet`, `--silent`, `--file=` work, `doc/getopt-long.md`). `N` on the last line discards the pattern space on purpose (POSIX; `tests/builtin-sed.sh` pins it).
- [ ] **`awk`:**
  - `END{print NR}` with no main rule does not read the input; `$0`/`NF`/`NR` are lost in `END`.
  - `RS=""` (paragraph mode) and a regex `RS` are not implemented (`RS` is one byte).
  - an empty line with a regex `FS` (`FS="a|b"`) gives `NF=1`, must be 0; the `"\x41"` string escape is missing.
  - `cmd | getline`, `print | cmd` and `system()` are parsed and dispatched through `struct awk_io.run_shell`,
    but `builtin_awk.c` leaves it unset (a clean runtime error: "not supported in this build"); wiring it to the
    evaluator (`$(...)`/`eval` machinery) is a self-contained follow-up.
  - `length`, `substr`, `index`, `match`, `printf %c` count bytes (conformant in the POSIX locale; character
    semantics wait for the UTF-8 plan). `for (k in a)` order is bucket order (unspecified in POSIX).
  - differential driver against gawk: `/tmp/claude-1000/aw.py` is scratch and gone with the machine; rebuild one
    from the cases above if needed.

---

## 9. `cp` and `mv`: what is left

`src/builtin/core/builtin_cp.c` holds `builtin_cpmv()`; the `cp` and `mv` rows (`BUILTIN_CP`/`BUILTIN_MV`,
`EXTRA_BUILTINS`, off by default) point at it, and `cmake/Builtins.cmake` adds `builtin_rm.c` when `mv`
is on (`builtin_rm_tree()` is the exported `rm -r` walk). Tests: `tests/builtin-cp.sh`,
`tests/builtin-mv.sh` (the `EXDEV` cases run when `/dev/shm` is another
file system).

Open:

- [ ] `-T`/`-t`; the `SHISH_CPMV_FORCE_COPY` test hook; messages in GNU wording (`target 'x': No such file...`
  instead of `cp: x: not a directory`).
- [ ] **Interrupting a copy:** an interactive shell ignores `SIGINT`, so a running `cp` of a large file
  cannot be interrupted; poll for it. Also `ENOSPC` handling and a 4 GiB sparse-file check (skip
  when the file system lacks holes), then the optional `copy_file_range()` fast path if the measured
  copy speed matters; hole preservation.
- [ ] **Portability pass:** WASI (Node harness), `cfg-mingw64` (`WINDOWS_NATIVE` rename/attributes; the
  mingw sysroot headers are not installed here, so it is only guarded with `CPMV_NOUNIX`, never
  compiled), musl/diet builds.
- [ ] **Size:** measure the pair against two separate entry points (`-DBUILTIN_CP=ON -DBUILTIN_MV=ON`,
  `strip`, `stat -c%s`) and keep the smaller layout.
- [ ] Documentation: `doc/builtins.md` entries, short `help_cp`/`help_mv` (section 15.2 counts help bytes),
  README builtin list.
- [ ] `ln` used to unlink an existing destination: `cp`/`mv` must not do that either (only with `-f`).

---

## 10. Regex engine `text/dfa`: what is left

Built as `text/dfa/` (header `text/dfa.h`, prefix `dfa_`; not `lib/dfa/`): Pike's NFA simulation
(`dfa_run.c`, one pass, bounded memory) and an explicit-stack backtracker (`dfa_bt.c`) for
patterns with back-references. `expr :`, `grep`, `sed` and `awk` run on it; tests are
`tests/builtin-{expr,grep,sed,awk}.sh`.

Open:

- [ ] **Lazy DFA** behind the same entry points (`dfa_test/prefix/search/submatch`) as a pure speed
  mode; not built (so `cbmap`/`hashmap` has no consumer for interning states). Only if a measured
  need appears. It needs a dev-only differential test (random patterns/subjects: DFA vs backtracker
  vs libc `regcomp`, including `(a*)*b`, `(a|aa)*b`, empty loops, 200 000-character subjects) and
  a test that forces the cache flush with a tiny limit.
- [ ] **More consumers**, only if wanted: `csplit` (BRE context lines), `ed`, `more` (`/re`), `pax -s`,
  `find -regex`. Not useful: `case`, `${x#pat}`, globbing (`path_fnmatch` is iterative and adequate).
- **Risks that still apply:**
  - backrefs make matching NP-hard: keep them off the NFA path and accept the exponential worst case;
  - the backtracker recurses once per group repetition: cap the depth or make single-atom repeats
    iterative so `\(a\)*` on a long line cannot exhaust the stack;
  - leftmost-longest holds for the overall match; sub-match choice deviates from the strict POSIX
    rule the way glibc does (musl/TRE is the stricter oracle);
  - `\| \+ \?` in BRE (`DFA_GNU`) are implementation-defined; decide with the first real user
    (≈30 lines in the lexer);
  - `sed`'s "empty regex = last regex" is run-time state: keep compiled regexes in the script's
    command array, not on the stack;
  - `w /dev/stdout` works, `r /dev/stdin` is deliberately left out (GNU-only).
- `expr` string comparison (`expr index` is fixed: first position of any character of CHARS).

---

## 11. Busybox-style applet mode: `exec -a cat shish` runs only `cat` (plan)

`ln -s shish cat; ./cat file`, or `(exec -a cat ./build/.../shish file)`, runs the `cat` builtin and exits with its
status; no shell is started. The decision is made from the basename of `argv[0]` alone.

**Which names are applets.** Every builtin whose source is in `src/builtin/*/*.c` (`core/`, `extra/`, `filter/`,
the coreutils-style utilities). The shell-special and shell-state builtins in `src/builtin/*.c` (`cd`, `export`,
`set`, `alias`, `eval`, ...) are never applets: they only mean something inside a shell. The map already carries
this split (the `file` column of `src/builtin/builtins.map` starts with `core/`, `extra/` or `filter/`), so no new
table is needed. The path is stripped (`/usr/bin/cat` -> `cat`); a leading `-` stays with the shell (login name).
A name that is not an applet (`sh`, `shish`, anything else) starts the shell as today.

**Where.** `sh_main.c`, right after the environment is imported into the root vartab (`env` reads it) and before
option parsing: look the basename up in `builtin_table` (new `builtin_applet(name)`, a variant of
`builtin_search()` that accepts only entries whose map file is not top-level), call `fn(argc, argv)` with the
original `argv`, flush `fd_out`/`fd_err` and `exit(status)`. In applet mode `SHELL` is not set, no options are
parsed, no history and no interactive setup run.

**What must stay live.** The shell runtime (fd table, vartab, builtin table): builtins write through `fd_out`, and the
builtins that run another command (`timeout`, `env`, `xargs`, `exec`, `command`) call `exec_command()`, which picks
builtin / function / program by table lookup. `timeout` already forks a builtin without exec
(`exec_command(..., X_NOWAIT)`, `builtin_timeout.c`) and kills the child by pid, so it needs no re-exec.

**What breaks, and the fix.** `exec_program.c` re-runs an `ENOEXEC` script with `execve("/proc/self/exe", sargv, ...)`
and `sargv[0] = argv[0]`; a script named like an applet (`cat`) would turn the re-executed shish into that applet.
`sargv[0]` becomes the fixed name `sh` (`$0` comes from `sargv[1]`, so nothing visible changes).

**Open points.** A map flag for "never an applet" among the `src/builtin/*/` names if one turns out to need the
shell (`dirs`/`pushd`/`popd` keep a stack in the shell: they are in `extra/` but must be excluded); `--help` text
comes from the builtin's `help_*`; `shish cat args` (explicit form) is deliberately not offered, it collides with a
script named `cat`.

**Tests.** `tests/applet.sh`: `exec -a cat "$SHISH_SELF"` and a symlink in a temp dir, stdin through `cat`,
exit status, a builtin with options (`wc -l`), `timeout 1 sleep 5` as an applet, a non-applet name starting a shell,
and the script-named-`cat` case for the `sargv[0]` fix.

---

## 12. Directory work: what is left

`lib/dirlist` (one directory) and `lib/walk` (a tree) are done, and no builtin calls `opendir()`/`readdir()` any more:
`rm`, `mv`'s removal, `chmod -R`, `cp -R` and `find` run on `walk`; `ls` and tab completion on `dirlist`. How they work,
the API and the safety rules are in `doc/directory-walk.md`; what each migration did is in `git log` and
`fixes/410`, `fixes/411`. Everything below is not done.

1. [ ] **New clients, written on `lib/walk` from the start** (they are in sections 23-25 as well; the walker is no longer
   a reason to wait):
   - `du`: `-a -s -k -x -H -L`; `-x` is `WALK_XDEV`, sizes come from `walk_stat()`, a hard link is counted once
     (a set of `(st_dev, st_ino)` for `st_nlink > 1`, one array sorted once).
   - `chown -R` and `chgrp -R` exist (2026-11-26, `src/builtin/core/builtin_chown.c`: `-R -h -f`) but walk with their
     own `opendir()` loop and one path buffer, not `lib/walk`; move them onto `walk` and add `-H -L -P -v -c`
     (`WALK_COMFOLLOW` for `-H`, `WALK_LOGICAL` for `-L`; `lchown()` for a link met in the tree, as now); the
     owner/group name lookup is `core/id_name.c` (id to name) and `lookup_id()` in that file (name to id), still
     separate from `ls`'s `getpwuid_r()`.
   - later: `hardlink` and `switch_root` (util-linux list), `install -d`.
   Each ships with a test that runs in a `mktemp -d` and checks what a link points at survived (as `tests/builtin-rm.sh`).
2. [ ] **Pathname expansion on `dirlist`.** Replace libc's `glob()` (and `lib/unix/glob.c` on Windows) by `lib/glob`: one
   `dirlist_read()` per path component (`DIRLIST_NOHIDDEN` unless the component's pattern starts with a dot) matched with
   `path_fnmatch`, results sorted. This is item 1 of the glob plan in section 15 (measured sizes there); write it on
   `dirlist` and `arena`, not on `opendir`.
3. [ ] **Close the check-to-open race in `lib/walk` and `lib/dirlist`.** A directory is `lstat`ed right before it is read, but
   it can still be swapped for a symlink between that and `opendir()`. Use `openat(O_NOFOLLOW | O_DIRECTORY)` plus
   `fdopendir()`/`getdents`, and `unlinkat()`/`fstatat()` relative to the directory descriptor, behind one `#ifdef` in
   `lib/walk` (expose `e->dirfd` and `e->name`, so no client changes except `rm`, which switches to `unlinkat`). This also
   removes the path-length limit of deep trees and makes every syscall O(1) in the depth. Test: a helper process that
   replaces a directory with a symlink while `rm -r` walks.
4. [ ] **`lib/walk` on Windows.** Today it only compiles (`stat` for `lstat`, no cycle check) and `walk_test` is skipped.
   Needs: `lstat` that sees reparse points (junction and symlink are `DL_LNK`, not entered), `WALK_LOGICAL` loop check by
   volume serial plus file index, `\\?\` paths beyond `MAX_PATH` in `dirlist` (not handled yet), `unlink`/`rmdir` of
   read-only entries in `rm`, and the unit test running under wine. Check `rm`, `chmod -R`, `cp -R`, `find`, `ls` under
   wine afterwards (only `shish.exe -c` and `ls` of a missing path have been run there).
6. [ ] **`cp -R` stats what the walker already knows.** The walker moved `cp -R` from 207622 to 207781 bytes because files still go
   through `cpmv_one()`, which `lstat`s again. Split `cpmv_one()` into the stat part and `cpmv_node(o, src, dst, st)`, and give
   the walker's cached stat (`walk_stat()`) to it: one syscall less per file and the size back below the old figure.
7. [ ] **`rm --one-file-system`** (`WALK_XDEV` exists; the message for the skipped mount point as in GNU `rm`), and the same
   for `cp -x` if wanted. `find -fstype` needs a mount table and is not part of this.
8. [ ] **Run the conformance suites in a sandbox.** `tests/run-tst.sh` changes into `tests/posix` (or `tests/yash`) and the harness
   makes its temporary directories there, with the developer's `HOME` and a real working directory. A test of `rm` once
   removed files outside its directory because an earlier `rm` followed symlinks. Make the wrapper create a private directory
   outside the repository, set `HOME` and `TMPDIR` to it, absolutize the testee and the test file, and run from there.
   Until then run `ctest` only with `-DDO_CONFORMANCE_TESTS=OFF` after changing `rm`, `mv`, `find` or `chmod`.
9. [ ] **c-utils.** The `c-utils` session was asked (2026-11-04) to copy `arena`, `dirlist` and `walk` into `../c-utils/lib/` and move
   its callers: first the flat ones (`pkgcfg.c`, `pathtool.c`, `compiler-wrapper.c`, `path_find.c`, `glob.c`,
   `directory_iterator.hpp`), then the `rdir` users (`logserial.c`, `genmakefile/{cmake,project,sources}.c`,
   `test_rdir.c`, `ls-R.cpp`), then `src/dirlist/list-r.c` (blocked on item 4 for its Windows code). Check what it adopted,
   keep its copies identical to ours (re-sync after every change here), and take its call sites that the API cannot express:
   decide each on its merits, the API was cut for the shish walkers.
10. [ ] **The editor (`mote`)** vendors `dirlist` (path completion in the palette, project tree) and `walk` (fuzzy finder: skip
    `.git` with `WALK_PRE` + `walk_skip()`, no `stat`) with `extract-c -J`. A `WALK_NOHIDDEN`/`WALK_SORT` flag was left out of
    `walk` because no shish client needs it; add it when the finder does. Windows support depends on item 4.

**Order:** 5 and 6 (small, existing code), 1 (`du` first), 8 before the next change to a deleting builtin, 2, 3, 4, then 7.
Items 9 and 10 follow the other side's schedule.

---

## 13. Where `lib/arena.h` would fit in `src/`, easiest first (plan)

`lib/arena.h` is already linked (`text/dfa`, `text/awk`), so using it in `src/` adds no new code, only call sites.
The AST arena (section 18) is described there and not repeated here; the expansion field list is done (`src/wordlist/`).
Rule of thumb: an arena fits where many small objects share one lifetime and die together, or die in LIFO order.
It does not fit objects freed one by one in any order (history ring, job table, hash entries, variables).

**stralloc and arena** (prerequisite for most items below). `stralloc` touches the allocator in exactly three places:
`stralloc_ready` (`alloc`/`alloc_re`), `stralloc_trunc` (`alloc_re`) and `stralloc_free` (`alloc_free`). Two steps:
1. [ ] **Freeze, no change to `stralloc`.** `stralloc_free()` already skips a buffer with `a == 0` ("not owned") and
   `stralloc_ready()` already copies such a buffer out to the heap before growing it. So
   `{ .s = arena_strndup(ar, sa.s, sa.len), .len = sa.len, .a = 0 }` is a valid read-only stralloc today. One helper,
   `stralloc_freeze(arena*, stralloc*)`, builds it and frees the heap buffer. Fix first: `stralloc_trunc` calls
   `alloc_re` on any `s`, so it must copy out when `a == 0`.
2. [ ] **Grow inside an arena, only if step 1 is not enough.** A scratch stralloc that lives in an arena needs the arena
   pointer, so a new trailing member `arena* ar` (NULL = heap, so `{0}` and `stralloc_init` stay valid): `ready`
   tries `arena_grow` (works when it is the newest allocation), else `arena_alloc` + copy and leaves a hole;
   `free` becomes a no-op. Costs 8 bytes per stralloc and one branch in three functions. Measure the holes before
   committing to it: scratch strings that are built and frozen at once never leave one.

**Candidates**
1. [ ] **`expand_brace.c` / glob** (trivial): **glob part done** (`wordlist_glob` copies the matches into the field
   list's arena and calls `globfree` at once; `expand_glob.c` is gone). `expand_brace.c` still `alloc`s its copies of
   a word; it works on a private tree copy and stays until brace and tilde expansion are read-only (section 18, order step 1).
2. [ ] **`eval_simple_command.c`, `eval_pipeline.c`, `exec_program.c`** (easy): **`eval_simple_command` done** (argv is
   `wordlist_argv`, one `arena_tell`/`arena_rewind` per command in `expand_arena`, no `alloca`). Left: the
   `envp`/`sargv` vectors in `exec_program.c` and `eval_pipeline.c` (`alloca` or `alloc` per command, `HAVE_ALLOCA`
   split); `var_count(V_EXPORT)` there is an O(n) walk (section 27).
3. [ ] **`source_alias.c`** (easy): `alias_frame`, `alias_popped` and the alias copies are pushed and popped in LIFO
   order while a line is parsed. `arena_tell` at push, `arena_rewind` at pop. Check `alias_popped` outliving a frame.
4. [ ] **`redir_*.c`, `eval_case.c`, `eval_command.c` heredoc** (easy): local `stralloc`s (`sa`, `delim`, `word`,
   `pattern`, `heredoc`) built per command and freed at the end; with step 1 they become one rewind. Low value alone.
5. [ ] **`prompt_expand.c`, `sh_loop.c` `cmd`** (easy): one buffer per prompt or per input line; keep as `stralloc`
   (single long-lived buffer is what `stralloc` is for). Not a candidate; listed so nobody tries.
6. [ ] **`sh_setargs.c`, positional parameters** (medium): `args->v[i] = str_dup(...)` plus the vector, replaced on
   every `set --`, function call and `shift`. A per-frame arena makes `sh_push`/`sh_pop` a `tell`/`rewind` pair
   and removes the free loop; needs `shift` to drop the first word without freeing it (arena just keeps it).
7. [ ] **`exec_search.c` snapshot, `exec_hash.c` path cache** (medium): the node snapshot (`snap->nodes`) lives for
   one lookup (arena fits); the hash entries (`exec_create.c`) are removed one by one by `hash -r`/`PATH` change,
   so they stay on the heap unless `hash -r` is the only way out (then one arena reset).
8. [ ] **`parse/` token and word buffers** (medium): each token is a `stralloc` then copied into a node. If the tree
   arena (section 18) exists, the parser allocates the node and the string straight into it and the temporary
   `stralloc`s shrink to one reusable scratch. Do not start before section 18.
9. [ ] **`eval_function.c` function bodies** (medium, part of section 18): `nfunc.name = str_dup(...)` plus `tree_copy`
    into a dedicated arena per function; redefinition frees the arena instead of calling `tree_free`.
10. **`var/` and `vartab/`** (hard, probably never): variables are set, unset and exported in any order and
    `var_export` hands pointers to the environment. Only the *value* of a `local` could live in a function-frame
    arena, which needs scope tracking `var` does not have. Leave on the heap.
11. **`history/`** (never): ring of entries freed one by one on overflow. Heap is right.
12. **`job/`, `fd/`, `fdtable/`, `fdstack/`** (never): objects with independent lifetimes and an fd tied to each.
    `fd_filter.c` `FD_BUFSIZE` buffer is one block per filter, nothing to gain.

**Order of work.** stralloc step 1 and the `stralloc_trunc` fix, then 1 + 2 (each is a leaf and removes more
code than it adds), then 3, 4, 6, 7. Items 8 and 9 belong to section 18. Every step is judged by the same test:
the binary does not grow (`size shish` before and after on `MinSizeRel`) and `alloc`-call counts per command in the
section 18 measurement drop. A step that grows the binary without lowering those counts is not merged.

---

## 14. Make alias, history and job control really optional (plan)

Details, inventories and the graded scenarios are in `doc/optional-subsystems.md`. Short form:

- [ ] **alias:** scenario 1 is done (one `struct alias_scan`, a heap list instead of the 8-entry table, `#if BUILTIN_ALIAS`
  at the choke points). **Scenario 3 is open:** module `src/alias/` + `src/alias.h`, one function per file,
  `builtin_alias.c` keeps only `alias`/`unalias` (no `builtin_alias.h`; `history.h` + `src/history/` is the precedent).
- [ ] **history:** H1 is DONE (stub header, `needs` entries drop `src/history/` and `term_search.c`). H2 (a read
  interface for the editor, with `fc`) is open; `-H`/`histexpand` stays an ignored flag.
- [ ] **job control:** the biggest. `src/job/` is also the shell's process table (every external command, pipeline
  member and `&` goes through it). J1 make interactive job control optional (`JOB_CONTROL` macro,
  `sh_monitor()` constant), J2 split `src/job/` into `src/proc/` (process table) and `src/job/` (jobs/fg/bg,
  terminal, banners), J3 a plain POSIX `proc` implementation when nothing needs the table.
- [ ] **Other dead code** (`doc/optional-subsystems.md`, "Other code that is useless when its builtin is off"):
  builtin-only helpers in `src/` (list A there) are still open. `src/filter/` is part of the evaluator and stays.
- [ ] **Decisions to take first** (the document's "Open questions"): `set -m` when job control is compiled out;
  whether `wait` may be off; `-H`/`histexpand`.

---

## 15. Make the binary smaller (musl and dietlibc are the targets)

- [ ] Size work: 15.1 opt-in flags, 15.2 help text, 15.3 internal `glob`, 15.6 `.bss` (below).

The pitch on the site and in `README.md` is "197 KB stripped". Every number is `stat -c%s` on a **stripped**
`MinSizeRel` binary, glibc dynamic, default builtins, x86_64.

```
measured 2026-10-17           stripped    .text
v0.10.0 (worktree at the tag)   201512   150921
HEAD (c6b3f65c), -Os dropped    328744   278564
HEAD with fixes/408             192248
```

**Fixed 2026-10-17 (`fixes/408`): `-Os` was dropped by CMake.** `check_falign_flags()`, `check_no_warnings_flags()` and
`check_cflag()` in `cmake/Checks.cmake` replaced `CMAKE_C_FLAGS_MINSIZEREL` (and `_DEBUG`) instead of appending, the
probe result was cached under one shared name, and `check_fno_optim_flags` tested its own macro argument; `flags.make`
read `C_FLAGS =`. Now it reads `-Os -falign-*=1 -fno-asynchronous-unwind-tables ... -ffunction-sections -fdata-sections`
and `_XOPEN_SOURCE=600` is defined correctly. A stale build directory keeps the poisoned cache entries: configure
into a fresh one. Measured (stripped, glibc dynamic, default builtins): 328744 before, **192248** after.

The table below is from 2026-08-22 (`c44eab01`, gcc 16 / musl-gcc / diet-gcc). v0.10.0 measures 201512 against its
142264; why (more default builtins, other flags) was not checked, so treat the absolute numbers as stale.

```
                         before 5.1   MinSizeRel 08-22   hand-tuned ceiling
glibc, dynamic (default)     189312         142264            136152
musl, static                 237472         195160            191936
dietlibc, static          does not build    152072            149088
```

The middle column is what a plain `-DCMAKE_BUILD_TYPE=MinSizeRel` produced; the right one adds LTO, `--icf=all` and `-no-pie`, which are
still opt-in. The dietlibc row is not a typo -- a *static* diet build
undercuts the old *dynamic* glibc one.

### 15.1 Remaining opt-in build flags

Not in the numbers above: LTO (`-DENABLE_LTO=ON`, worth ~8%), `--icf=all`
(needs gold or lld), and `-no-pie` (drops `.rela.dyn`, at the cost of
ASLR for the executable). Stacked on the glibc dynamic build, the tuned
result is 136152 bytes (vs 142264 for plain `MinSizeRel`).

Notes from measuring:

- `--icf=all` needs gold or lld. **gcc `-flto` + `ld.lld` is broken**
  (lld cannot read GCC bitcode: `undefined symbol: main`), and it fails
  *at configure time*, so every `check_include_file` silently reports
  "not found" and the build then dies somewhere unrelated. Use gold
  with gcc; lld only with clang.
- `-DMINSIZE_STRIP=OFF` turns off the post-link `strip` of `.comment`,
  `.note*`, `.eh_frame`, `.eh_frame_hdr`.

### 15.2 Help and usage text: ~13 KB of a 136 KB binary

`.rodata` is 18662 bytes, and the 38 `help_*` strings are 10234 of
them -- 55%. On top: 848 bytes of usage strings and a 1760-byte
`builtin_table` in `.data.rel`. Roughly 10% of a tuned binary is text
that only `help` and usage errors ever print.

Wanted: `-DENABLE_HELP_TEXT=OFF` that nulls the `help`/usage fields of
`struct builtin`. Disabling the `help` *builtin* does not help today --
`builtin_table.c` names every `help_*` symbol, so they all link anyway.

Related, smaller: packing the two `char*` fields into offsets in one
string blob removes 56 relocations from `.data.rel.ro`.

### 15.3 Stop dragging libc subsystems in for one caller each

Measured in the musl static build:

| symbol pulled in | bytes | why | replacement |
|---|---|---|---|
| `pow` (+ libm) | 1916 | `A_EXP` in `expand_arith_binary.c:51` | integer `**` loop -- shell arithmetic is integer, so `pow()` is also a correctness hazard |
| `glob` + `do_glob` + `fnmatch_internal` | ~5200 | `wordlist_glob.c` | the shell already has `path_fnmatch` (1564 bytes); glob = `dirlist` + that |
| `__qsort_r` | 991 | `term_complete.c:60`, sorting completions | insertion sort over a handful of names |

`lib/unix/glob.c` is `#if WINDOWS_NATIVE` only, so every Unix build takes libc's. `wordlist_glob.c` has no `#if` in
its body: it includes `lib/glob.h` on `WINDOWS_NATIVE` and the system `<glob.h>` elsewhere, and calls `glob()`
unconditionally (the `HAVE_GLOB`/`HAVE_GLOB_H` probes in `CMakeLists.txt`, `configure.ac` and `config.h.cmake` have
no reader left: delete them, or let `USE_LIBC_GLOB` below take their place). The Windows `glob()` is wide: it
converts the pattern with `u8tou16`, calls `FindFirstFileW`/`ExpandEnvironmentStringsW` and returns UTF-8 names
(1808 B, mingw `-Os`). Run under wine through a stand-alone driver (`*`, `sub/*`, `é*`, `é?.txt`, a no-match
pattern) and again through `shish.exe` (`echo /usr/*`).

**Plan: an internal POSIX `glob`, and a `USE_LIBC_GLOB` option (2026-09-19).**
Policy for everything shish re-implements that libc also has: use libc's
where it costs nothing (dynamic linking) *unless* the libc function has no
`(ptr, len)` form and we need one — then the internal one is always used.
`fnmatch(3)` is the example: NUL-terminated only, so `path_fnmatch` stays
internal for `case`, `${x%pat}` and (section 10) regex bracket sets.

What each build carries for glob today (all measured 2026-09-19 except
musl, which is the figure above):

| Build | glob-related libc code in the binary |
|---|---|
| glibc, dynamic | 0 B (imports `glob64`/`globfree64`) |
| dietlibc, static | 3469 B: `glob` 1767 + `glob_in_dir` 751 + `globfree` 63 + `fnmatch` 888 |
| musl, static | ≈5.2 KB (table above) |
| glibc, static | 31 KB of code: `glob.o` 11.8 KB + `fnmatch.o` 19.2 KB (`libc.a` members; locale code they pull in not counted) |
| Windows | internal `lib/unix/glob.c`: 1808 B (mingw `-Os`, wide API + UTF-8 results) |

1. **Write `lib/glob/` (POSIX flavour)**: `dirlist_read` per path
   component (section 12 item 2) + `path_fnmatch` (with `PATH_FNM_PERIOD`), same `glob()` /
   `globfree()` names and `gl_pathc`/`gl_pathv` as `lib/glob.h`, so
   `wordlist_glob.c` needs no change beyond the one `#include` that picks the header
   (`WINDOWS_NATIVE` today, `USE_LIBC_GLOB` then). Estimate ≈150-200 lines, ≈1.2-1.8 KB (Windows
   version as the comparator; not written yet).
2. **CMake `USE_LIBC_GLOB`** = `AUTO` (default): ON for a dynamically
   linked libc that has `glob` (glibc dynamic: 0 B, and libc's glob is
   locale-aware), OFF for `LINK_STATIC`, dietlibc and Windows. When OFF
   the internal one is built and libc's `glob`/`fnmatch` are never
   referenced. Net saving when OFF: ≈2 KB dietlibc, ≈3.5 KB musl, ≈29 KB
   static glibc.
3. **Not identical to libc's glob — decide each, then test:** result
   order (`strcoll` vs bytes; same in the C locale), `[^…]` as negation
   (glibc accepts it, `path_fnmatch` takes only `[!…]`), backslash
   handling, leading-`.` rule, no-match/error return values and the
   `errfunc` callback. In exchange, pathname patterns and `case`/`%`/`#`
   patterns finally use **one** matcher (the open
   `quote-backslash-escaping-broken` entry in `BUGS` is about expansion and quoting, not about
   which matcher runs, so this does not fix it).
4. **Verification:** a dev-only differential script over a fixture tree
   (dotfiles, brackets with classes, escaped metacharacters, symlinks,
   unreadable directories) comparing the internal backend with libc
   `glob64` in the C locale, plus `tests/` cases for what POSIX 2.13
   specifies (`/` never matched by `?`/`*`/`[...]`, leading period matched
   only explicitly, results in collation order, unmatched pattern left
   as is — `wordlist_glob.c` already handles the last). Must pass in both
   `USE_LIBC_GLOB` settings; ASan+UBSan gate as usual.
5. Interaction with section 26: with the internal `glob`, `?` and `[...]` in
   *pathname* patterns become UTF-8-aware for free once `path_fnmatch` is
   (M3), and the `setlocale` question in section 26 (C) disappears for
   static builds.

Other libc duplicates were surveyed and are **not** worth an option
(default glibc-dynamic build, unstripped relink, function sizes from
`nm -S`): `str_*`/`byte_*` are already macros over libc (`lib/str.h:59-61`,
`lib/byte.h:63-68`); thin wrappers `path_getcwd` 100, `path_readlink` 64,
`path_basename` 64, `mmap_read`+`mmap_read_fd` 219, `shell_gethostname`
88 total ≈0.6 KB of ≈107 KB of code; `path_canonicalize` 591 +
`path_resolve` (formerly `path_realpath`, 298) implement the *logical* path (`cd -L`) that
`realpath(3)` cannot; `shell_getopt_r` 350 is reentrant where libc's
`getopt` is not; `fmt_*`/`scan_*` have no libc equivalent without stdio.
One is a correctness question, not a size one: `path_gethome` (281 B)
looks up home directories without libc's `getpwnam`, so a dynamic build
misses NSS-provided users (LDAP etc.) — check before touching it.

### 15.4 `LINK_STATIC` mem-routine switch -- decided: keep the in-tree `byte_*`/`str_*` loops

Re-measured 2026-09: switching the whole family to libc's routines for static builds makes `text` *larger*
(musl +912 bytes, dietlibc +563, glibc identical), because the macros expand at every call site. The loops cost
speed only against an assembly `memcpy` (musl, glibc), and no shell workload shows it. If one turns up, make a
per-function exception (`byte_copy` over `memcpy`), not a per-libc switch.

### 15.5 Builtin set

`-DBUILTINS=all` costs 26 KB over the default set
(215232 vs 189312 stripped). The `EXTRA_BUILTINS` group (`cat`, `chmod`,
`ln`, `rm`, `mkdir`, `mktemp`, `uname`, ...) is what the container and
agent-sandbox pitch is built on, so it is not obviously droppable -- but
a documented "what does each builtin cost" table would let a distroless
image pick. Largest single builtins, text+data of the object:
`trap` 3987, `test` 3824, `printf` 3778, `expr` 3216, `set` 3120.

### 15.6 Not binary size, but on the same pitch: `.bss` (262 KB -> 54 KB, 2026-12-24)

Done: `sig_stack` is allocated per signal at its first push (155648 -> 512 bytes), `term_inbuf` is 4096 (was 65535). Left below: `fdtable_table`, `fd_list`, `trace_buf`, `buffer_1_space`/`buffer_2_space` (65535 each).


`sig_stack` 155648, `term_inbuf` 65535, `fdtable_table` 8200, `fd_list`
8192. It costs no file bytes and no RSS until touched, but a shell that
advertises itself for sandboxes should not reserve 155 KB of signal
stack. Worth a look after the above.

### How to measure

```sh
cmake -S . -B /tmp/sz -DCMAKE_BUILD_TYPE=MinSizeRel -DDO_TESTS=OFF \
      -DBUILD_SHFORMAT=OFF <options>
cmake --build /tmp/sz -j8 && strip /tmp/sz/shish && stat -c%s /tmp/sz/shish
size -A /tmp/sz/shish          # per-section, spots .eh_frame-style bloat
nm --size-sort -S -td /tmp/sz/shish | tail -30
```

Always compare stripped sizes, and always re-run `tests/*.sh` with the
result -- `builtin-rmdir.sh` and `fixed.sh` already fail on `main`, so
match against a baseline rather than expecting green.

---

## 18. Arena allocator for the AST (`lib/arena` exists; `text/` uses it, `src/` does not yet)

`src/tree.h`'s AST is a graph of individually `malloc()`'d nodes
(`tree_newnode()`) plus separately `malloc()`'d string buffers hanging off
several of them — one `malloc`/`free` pair per node, even though a tree's
real lifetime is always "parse it all at once, evaluate, throw the whole
thing away" (`sh_loop.c`). `lib/arena.h` is a generic bump allocator (pluggable
source, `arena_tell()`/`arena_rewind()` for nested lifetimes, `arena_grow()` for the newest
allocation only); only `text/dfa` and `text/awk` use it so far, nothing in `src/` does.

Design decisions already worked out (full reasoning in git history —
2026-07-23/24 commits):

- **One arena with marks, or a stack of arenas.** Every independent
  parse-evaluate-free scope (`sh_loop.c`, `builtin_eval.c`,
  `builtin_source.c`, `builtin_expr.c`, `prompt_parse.c`,
  `builtin_trap.c`'s inline parse) nests strictly via ordinary call-stack
  recursion — shish is single-threaded, so arenas never need to overlap
  without nesting. Push one per scope; `arena_reset()`/`arena_free()` it
  wherever `tree_free()` is called today; `arena_tell()`/`arena_rewind()`
  gives the same nesting inside a single arena.
- **`tree_free()` mostly disappears, not just changes signature.** Most of
  its current call sites just free a subtree still inside the current
  statement — those calls simply go away, since the dead nodes just wait
  for the enclosing arena to reset. Only the handful of true scope
  boundaries above get an `arena_reset()`/`arena_free()` call instead.
- **Two things can't live in the transient arena:** function bodies and
  trap bodies, since both must outlive the statement that defines them.
  Trap bodies already parse through their own independent `parse_init()`
  call, so they can just get their own dedicated, never-reset arena.
  Function bodies parse inline as part of the defining statement and are
  deep-copied into long-lived storage at adoption time by `tree_copy()`
  (`src/tree/tree_copy.c`, mirrors `tree_free()`'s per-kind switch). Once
  the arena lands, `tree_copy()` must switch from allocating loose nodes
  to bump-allocating into the function's own dedicated arena.
- **`stralloc` doesn't fit an arena** — it grows via `realloc()`, which
  can't work once other data has been bump-allocated after it. Two ways
  in: the parser keeps building in its one reusable heap `p->sa` and
  freezes the result with `arena_strndup()` (one copy, no waste); or, only
  when the string is the newest allocation, `arena_grow()` extends it in
  place and `arena_trim()` freezes it. `arena_grow()` never copies (that
  would leave a hole); it returns NULL and the parser falls back to `p->sa`.
  This covers the tree's own write-once-at-parse-time strings:
  `nargstr` (as its `strview view` overlay of `stra`), `nargparam.name`,
  `nfor.varn` and `nfunc.name` (populated once during parsing).
  (`narg.stra` no longer exists.) Packing a node and its string tightly
  adjacent in the arena is safe with no alignment padding, since
  `src/tree.h`'s node structs are already `__packed`.
- **Expansion results are a separate problem, now solved separately.** Words expand into a `wordlist` in
  `expand_arena`, not into the parse arena or into nodes (`src/wordlist/`, done).
- **Possible future: precompiled/cached AST on disk.** Serialize arena
  blocks with node pointers rewritten to offsets; on load, run one linear
  fixup pass turning offsets back into real pointers (structured like
  `tree_free()`'s own `switch(node->id)`) — after that, every existing
  tree-walking function works completely unmodified. A more invasive
  "offsets natively everywhere, zero-copy `mmap()`" design is possible but
  touches every tree-walking call site for a benefit unlikely to matter
  next to lexing/parsing cost.

### Leverage and size of the migration (measured 2026-10-07, not implemented)

Measured by parsing `tests/fixed.sh` (6415 lines) with `shformat` (tree kept) and `shish -n` (parse, then `tree_free`),
callgrind and valgrind, MinSizeRel build.

| | measured |
| --- | --- |
| mallocs for one parse | 52816: 28130 nodes, 20664 string buffers, about 4000 other |
| tree held in memory | 2.18 MB of heap in 40632 blocks (`mallinfo2`) |
| instructions, parse + `tree_free` | 100.7M (about 15.7k per line); allocation and free are roughly a quarter: `tree_free` about 16.6M, `alloc` about 8.7M |
| `parse_word`'s `stralloc_catc` | 472000 calls, 10.5M instructions, about 10% of the parse |

By design metric:
1. **Binary size:** small. `tree_free` (811 bytes of text, 213 lines) goes, about 36 call sites with it (10 are parser
   error paths); `tree_copy` stays (function bodies are copied into their own arena). The tree objects are 2.7 KB in
   all. Expect about 1 to 1.5 KB; unmeasured.
2. **Lines and complexity:** about 213 lines out of `tree_free.c` and 36 free call sites, about 100 lines of arena
   plumbing back: a few hundred lines fewer overall.
3. **Fragmentation and memory:** the largest gain. A string buffer is `len + len/8 + 30` bytes today (36 for a
   5-character name) plus a malloc header; `arena_strndup` makes it 6. Nodes lose their 8 to 16 byte headers. Estimate
   for that file: about 1.1 MB in the arena against 2.18 MB on the heap, roughly half (an estimate, not built).
4. **Execution time:** about 20% of the parse and free instructions, which is about 3.9k instructions per line or
   1 ms per 1000 lines of script. Scripts spend their time in `fork`/`exec`, so end to end it barely shows; it
   matters for very large scripts and for `eval` in a tight loop.

Size of the refactor: `tree_newnode` is called from 23 files (28 sites) and takes an arena; `tree_free` at 36 sites,
`tree_copy` at 10 (function definitions, traps, and the per-execution tilde/brace copies); `nargstr.stra` is used at 62
sites, 25 of them in `expand_tilde.c`, which rewrites text in place on private copies, so `nargstr` moving to the
`strview` it already overlays means those rewriters work on copies. The risk is lifetimes, not volume: function and
trap bodies outlive their statement; `exec_function_retire` already defers freeing bodies that are still running and
has to survive as a deferred `arena_free`; nested `eval`/`source` need strictly nested arenas; every longjmp landing
needs the rewind that the wordlist port added for `expand_arena` (`eval_jump`, `eval_return`, `eval_exit`).

**Order, cheapest and most certain first:**
1. [ ] **Per-execution tree copies into `expand_arena`.** `expand_args`, `expand_vars`, `expand_param`, `eval_case` and
   `redir_eval` copy a subtree and free it on every execution of a command containing `~` or `{a,b}`. An arena-aware
   `tree_copy` (copy into `expand_arena`, no free; the rewind per command already exists) removes about 8 sites of
   malloc and free per execution, a cost that grows with the loop count, unlike parse cost.
   The same step makes tilde and brace expansion read-only (expand the word once per alternative with chunk k
   replaced), after which `tree_copy()` is only used for function and trap bodies.
2. [ ] **`parse_unquoted`/`parse_word`: copy runs, not characters** (separate from the arena): the 472000 `stralloc_catc`
   calls are about 10% of the parse, probably as many instructions as the whole arena saves.
3. [ ] **The parse-tree arena itself,** for the memory halving, only if the lines and size savings above still look
   worthwhile after 1 and 2; one arena per parse scope as described above.

### `stralloc` slack in the tree and elsewhere, and `strview` (measured 2026-10-07, not implemented)

`stralloc_ready` allocates `len + len/8 + 30` bytes, a minimum of 31 for a one-byte string, and glibc rounds a 31 to 40
byte request up to a 48 byte chunk (`n + 8` rounded to 16, at least 32). The rule suits strings that grow; most of these
never do. `valgrind --tool=dhat` attribution by caller:

| where | blocks | finding |
| --- | --- | --- |
| parse tree word text (`parse_string` into `nargstr.stra`) | 12588, 11102 live | about 10 characters each, 48 byte chunks instead of 32 |
| parse tree parameter names (`parse_param`) | 1915 | each exactly 31 bytes |
| all live `stralloc` after parsing `fixed.sh` | 13058 blocks, 527 KB | at least 392 KB (74%) is slack |
| `var_setsa` (plain `x=...` assignment) | 19576 in 3000 loop iterations (40% of all) | frees the variable's buffer and mallocs a new one every time; only `var_setv` reuses capacity |
| `$((n+1))` operands (`expand_arith_expr`, string-mode `value`) | about 18400 | one 31+ byte malloc and free per operand |
| `case` subject and pattern (`eval_case`, `expand_catsa`) | 3006 | one buffer each, 143 bytes in the benchmark |
| `var_init` name buffers | 527 | 31+ bytes each |
| `sh_push` | 150 | copies `cwd` for every `$(...)` or subshell |

Not measured: the line editor and history (`src/term`, `src/history`, about 20 files use `stralloc`) and builtins such
as `read` and `command`.

**Fixes, cheapest first:**
1. `var_setsa` reuses the buffer when the new value fits (as `var_setv` does): about 6 malloc/free pairs less per
   loop iteration in the 400-variable benchmark.
2. `$((...))` operands and `eval_case` scratch take a pooled buffer (`wordlist_pool_get()`, which keeps its
   capacity): 0 mallocs.
3. `parse_string`: when the node's string is still empty (the common case), allocate exactly `len + 1` and copy;
   later chunks keep the growing path. Same number of mallocs, about 16 bytes less per block on about 11000 blocks:
   roughly 180 KB, 8% of the 2.18 MB tree. A shrink pass at the end of the word does **not** work: glibc cannot split
   a 48 byte chunk to 32 in place (the 16 byte remainder is below the minimum chunk), so the first allocation has to
   be the right size.
4. A smaller global minimum (8 instead of 30) would help everything, but `parse_string` and others append a character
   at a time, so it means more regrowth; fix the callers instead.

**Could the tree use only `strview`?** `nargstr` already has the union (`stralloc stra` / `strview view`, `tree.h`),
and `tree_cat` is the one reader of the view side.
- **Type change alone: about nothing.** A view is 16 bytes against 24, so `nargstr` goes from 56 to 48 bytes, but glibc
  rounds both to a 64 byte chunk (live: 12986 blocks of 56 bytes, `nargstr` and `nargparam`). It only pays together
  with `struct location` (16 bytes, token position) shrinking to 8: 40 bytes is a 48 byte chunk, 16 bytes less on
  about 11000 nodes (about 180 KB).
- **With the arena it is the real prize.** A packed 48 byte `nargstr` with its text directly behind it in the same bump
  allocation is about 58 bytes per word part; today it is a 64 byte node plus a 48 byte string, about 112. Roughly
  half for those nodes, about 700 KB of the 2.18 MB.
- **Obstacles.** `parse_string` merges several chunks into one node and a here-document body appends line by line, so
  the parser keeps building in `p->sa` and freezes the string when the node is complete (exact-size appending would
  be quadratic on long bodies). The in-place text rewriters (`expand_tilde.c` about 25 of the 62 `nargstr.stra` uses,
  `expand_brace.c`, `tree_copy.c`) work on private copies and would write new views into `expand_arena`, which is
  rewound per command anyway.
- **Order:** fix 3 above now; fold the `strview` conversion into the arena migration (step 3 of the list above), not
  before it.

---

## 19. Pull-based filter chaining: what is left

`eval_pipeline()` chains a pipeline's whole non-last prefix straight into the true last stage through
in-process buffers (`FD_FILTER`, `struct filter_ops`, `pipeline_filter_prepare_chain()`) when every
non-last stage is a filter-capable builtin with literal argv; a runtime decline (`grep -c`/`-q`) rolls
the chain back and the pipeline forks as before. No `fork()`/`pipe()` runs for `cat file | grep -E '(a|b)' |
sed '...'`. Both `sed` and `grep` are optional builtins, so nothing outside
`src/builtin/{extra,filter}/builtin_*.c` may name them, and every build must still compile with either
or both off.

Open:

- **`!HAVE_FORK`/WASI builds get correctness, not just speed, from this.**
  `eval_pipeline_sequential()`'s per-stage full-materialization fallback (`eval_pipeline.c`) hangs on an
  infinite producer (`yes | sed ... | head` never finishes stage one). An `FD_FILTER` chain needs no
  `fork()`/`pipe()` for its own stretch, so decide whether `eval_pipeline_sequential()` should try
  chaining first and fall back to full materialization only when the chain is not entirely steppable
  builtins. It does not attempt chaining yet.

### Cooperative pipelines: every builtin streaming, without fork() (plan)

State (checked 2026-12-22):

- chaining needs every non-last stage to be a filter builtin with literal argv: `cat "$f" | head` forks;
- `!HAVE_FORK`/WASI never chains: each stage's whole output is buffered;
- `sed`'s step runs the whole input on its first call (`yes | sed ... | head` cannot end);
- `sort` has to collect everything; the other filters stream;
- `awk`, `tee`, `echo`, `printf`, `find`, `ls` and the rest are not filters.

Steps, in order:

1. [ ] `sed_step`: one input line per call (`text/sed` needs a resumable run).
2. [ ] Let `eval_pipeline_sequential()` chain the steppable prefix and the last stage.
3. [ ] Chain words with expansions: expand in pipeline order, decline on `$( )` and side effects.
4. [ ] `awk` and `tee` as streaming filters; `filter_eager` (below) for finite producers. To settle
   first: a chained stage is pulled on demand, so `echo x | tee f | true` would never write `f` (the
   same for `awk`'s `print > file` and `system()`). Decided 2026-12-24: `tee` and `awk` keep forking.
   Fork-less builds run each stage to completion, so nothing is lost there today (checked on WASI); if
   they ever chain such a stage, warn the user that what is never read is never processed.
5. [ ] Poll Ctrl-C in the step loop, so an endless chain can be stopped.
6. [ ] Open: compound commands, functions and external commands as stages. The evaluator recurses on
   the C stack, so suspending a stage needs a resumable evaluator or one stack per stage
   (wasm has neither without asyncify). Until then they stay buffered without fork().

### Builtin scheduling through the buffer op (requirement, design first)

Builtins that are not filters must run in a chain without `fork()`/`pipe()`: the writer at the
start (`set | grep X`) and the reader at the end (`... | { read a; }`, `read`).

- `fd_out->w.op` / `fd_in->r.op` get a scheduling callback in place of `write(2)` / `read(2)`.
- Buffer full (writer) or empty (reader): the op suspends that builtin and runs its neighbour.
- The builtins stay unchanged; only the op differs. See `doc/zero-copy-chain.md` 3.2.
- How to suspend them, per platform (native, asyncify, fibers, JSPI): `doc/builtins-async.md`.

A lone builtin goes through the same op: `cat file`, not redirected, not piped.

- Output in small pieces, by the kind of fd: a tty line by line (bounded chunk if no newline
  comes), a pipe or file in blocks. Today `filter_drain()` flushes per input window, not per line.
- Ctrl-C: stops it, status 130. Works already (`filter_drain()` polls, `doc/interrupt.md`).
- Ctrl-Z: stops it like a child, although no process exists. Nothing handles `SIGTSTP` yet.
  The shell catches it, parks the task as a job without a pid and returns to the prompt;
  `fg` resumes, `bg` steps it while the shell waits for input, `jobs` and `kill` see it.
- A parked task owns its context, buffers and fds: the scope it started in may be gone.
- A filter needs no stack of its own for this (stop calling `step()`); any other builtin does.

A task's "%N" is its virtual PID:

- `job_find()` already parses "%%" "%+" "%-" "%n" "%str" "%?str"; the job needs a form with
  `nproc == 0` that holds the task.
- `kill`, `wait`, `jobs`, `fg`, `bg` and any other builtin taking a PID accept it.
- Signals are virtual, delivered by the scheduler: STOP/TSTP parks the task, CONT resumes it,
  INT/TERM/KILL end it with status 128+n. `kill_job()` and `job_resume()` use `killpg()` today.
- A job mixing tasks and processes (an external stage) gets the signal on both.
- A program cannot reach a task: `/bin/kill`, or another process.
- "$!" of a task is "%N" (decided), a deliberate departure from POSIX's decimal PID. So
  `kill $!` and `wait $!` work, and an id is not reused while "$!" or `wait` can still name it.

Open, decides the design:

- One end not steppable: no second stack needed, the op calls the neighbours' `step()`. Under a
  writer this needs a "need more input" return from `step()`, which does not exist yet.
- Both ends not steppable: the suspended one needs its own stack (`ucontext` or a hand-written
  switch). wasm has neither without asyncify: keep the buffered fallback there.
- A switch also swaps the stage's subshell state (variables, cwd, traps, fds).

### Fewest forks (plan)

Goal: the minimum the OS forces. A fork only to start an external program, and not even then
when the shell has nothing left to do afterwards (exec). Builtins, functions, compound commands,
pipelines of them and "&" jobs of them never fork.

Forks counted with strace, static build with all builtins (2026-12-22):

| command | now | goal | why it forks now |
|---|---|---|---|
| `shish -c /bin/true` | 0 (was 1) | 0 | done: the last command is exec'ed |
| `echo a \| cat`, `echo a \| while read x; do :; done` | 0 (the `while` form: 1) | 0 | `echo` is a filter now |
| `cat $v \| grep x`, `f \| grep x` | 1 | 0 | only literal words and builtins chain |
| `cat f \| { read a; }` | 2 | 0 | chain pump (double fork) for a compound last stage |
| `cat f \| /bin/cat` | 3 | 1 | double-forked pump plus the command |

Without a fork (order of work, each keeps the fork path as the fallback until it is complete):

1. [x] Exec the tail command of `-c`, a script and a forked stage when no trap, job or redirection
   scope needs the shell afterwards. Done 2026-12-24 for an external simple command that ends `-c` or a script file
   (`tests/forks.sh`); not for a builtin, a function, a compound command, a pipeline or an AND-OR list, and not for
   a script read from stdin (the shell would have to peek at a pipe).
2. [ ] External last stage: start it, then let the shell pump the chain itself and wait.
3. [ ] Every builtin a filter: `echo` is one (2026-12-24, `echo a | cat` forks 0 times, `tests/forks.sh`, own
   `echo_ops` rather than the generic `filter_eager`); `printf` too (same day, `printf_ops`; quoted words with backslashes chain as well); `set`, `alias` and `pwd` are eager producers (`builtin_eager.c`,
   the forms that only read); open: `jobs` (it drops finished jobs as it lists them), `sed`, `awk`, `tee` stepping. A builtin that reads the real fd 0 itself would miss a chain
   (`find -ok` did; fixed to read `fd_in`): check one when it joins.
4. [ ] Chain words with expansions, redirections and assignments per stage.
5. [ ] Cooperative tasks: a stage that is a compound command, a function or a non-filter builtin runs
   as its own task, switched when a pipe buffer is empty or full. This needs a resumable
   evaluator (explicit frame stack, no recursion in C) so it also works in wasm; a stack per task
   would only work natively. The largest item: design it first, it covers 6 and 7 too.
6. [ ] External command in the middle of a chain: fork only the program; the scheduler moves the data
   between it and the in-process stages.
7. [ ] "&" of any shell command (builtin, function, compound command, pipeline of them): a task and a
   "%N" job, run while the shell waits or reads input. "$!" is "%N"; `wait`, `fg`, `bg`, `jobs`,
   `kill` work on it (see "A task's %N" above). An external program stays a process with a real
   PID; a job that execs or must outlive the shell forks.

Each step gets a test that counts forks (`SHISH_TRACE=job,exec,eval`), so they cannot creep back.
What a task must not share with its neighbours (variables, cwd, traps, fds) is what subshells
already snapshot and restore; a task switch has to swap it, which is part of the step 5 design.

### Which builtins would benefit from being a filter (2026-09-27)

Filter-capable today: `cat`, `grep`, `sed`, `sort`, `head`, `tail`, `uniq`, `cut`, `nl`, `tr`, `paste` and the compress/uncompress family. A chain needs *every* non-last stage to be one (the last
stage already runs in-process and reads the chained buffer), so a single non-capable builtin anywhere
in the prefix (`echo x | awk ... | sed ...`) sends the whole pipeline back to `fork()`+`pipe()`.
What matters is therefore position: **producers** (first stage, no stdin) and **middle stages**.

| builtin | role | verdict | how |
|---|---|---|---|
| `echo`, `printf` | producer | **highest value**: `echo "$x" \| grep ...`, `printf '%s\n' ... \| sort` are the most common first stages of all | eager (see below), ~10 lines each |
| `awk` | middle | **high**: `grep ... \| awk ... \| sed ...` is a standard idiom; `text/awk` already reads through `fd_in` | streaming, like `sed`'s filter (`awk_state` reads records) |
| `tee` | middle | **high**: `cmd \| tee log \| next`; side effect (write files) plus pass-through | streaming: copy in `read()`, write the files as bytes pass |
| `find`, `ls` | producer | medium: `find . -name '*.c' \| grep ...`, `ls \| wc -l` | eager |
| `set`, `alias`, `export -p`, `readonly -p`, `trap`, `type`, `command -v`, `jobs`, `umask`, `pwd` | producer | medium: `set \| grep ^X`, `alias \| sed`, `jobs \| wc`; read-only views of shell state | eager |
| `basename`, `dirname`, `realpath`, `readlink`, `which`, `uname`, `hostname`, `expr` | producer | low: normally used inside `$(...)`, not a pipeline | eager, free once the adapter exists |
| `wc`, `digest` | sink | low as a filter: a sink emits one line at EOF, and as the *last* stage it already chains; only `x \| wc -l \| y` benefits | eager |
| `xargs`, `timeout`, `env`/`nice`/`nohup` (planned) | runs another command | **no**: the output belongs to the executed command (real fds, forked child), nothing to hand back in-process | none |
| `cd`, `read`, `export`, `set` (assigning forms), `.`, `eval`, `exit`, `mktemp`, `sleep`, `kill` | state / no stdout | **no**: side effects on the shell must happen in the shell, a chained stage runs lazily and possibly never | none |
| `date`, `id` (builtins, not filters yet); planned: `du pathchk` | producer | as `find` | eager |

**One adapter covers every "eager" row.** A generic `filter_eager` ops table in
`src/builtin/builtin_filter.c` runs the builtin's normal entry point on the first `read()` with `fd_out`
redirected into a `stralloc` (the same `FD_SUBST` mechanism `$(...)` uses) and, for a consumer, `fd_in`
set to the upstream buffer; then `read()` hands the bytes out and `status()` returns the exit code.
A builtin opts in with one table entry (`&filter_eager`), no per-builtin code. Trade-offs: the whole
output is held in memory, and an eager stage does not stop early (`yes | head` would never end, so
`yes` stays out); real streaming stays with `cat grep sed head ...` (and `awk`, `tee` once they are filters). It must decline (`open()`
returning NULL, nothing printed) for anything that changes shell state, which is the "no" rows above.

---

## 20. Tab-completion: context-aware, and extensible through `complete`

- [x] Phase 1: all reserved words at command position (the closers `done`, `esac`, `fi` too).
- [ ] Phase 0: refactor `term_complete.c` and add a test switch. LOCKED with Phase 5 (`doc/complete-plan.md`).
- [x] Phase 2 rest: `<` and `>` end a word; directories listed with `/`; the list only when TAB inserts nothing.
- [ ] Phase 3: context and sources. A TAB over 15000 PATH entries takes under 30 ms, so no index yet. Also done: `NAME=` values, commands after `command exec env nohup nice xargs type which hash`, aliases for `unalias`/`alias`; open: `set -o` names, user names, a table instead of the if-chain. Done 2026-12-24: `$PATH` commands at the command word, directories for `cd`/`pushd`,
  variable names (`$HO`, `${HO`, `unset`/`export`/`readonly`), `in` after `for NAME`/`case WORD`. Also done: `kill -SIG`, `%N` jobs (`fg bg wait kill jobs`), the signal after a `trap` action. Also done: `$VAR/` and `${VAR}/` in a path (`~user/x` always worked). Open: user names after `~`, a `$PATH` index. "Display all N?" is asked above 100 candidates.
- [ ] Phase 4: valid reserved words across lines.
- [ ] Phase 5: `complete`/`compgen`/`compopt`. LOCKED, plan in `doc/complete-plan.md`.
- [ ] Phase 6-7: polish, exactness through the parser (optional).

**Not started beyond the first slice; this section is the plan.** (The
file is `src/term/term_complete.c`; there is no
`term_completion.c`.) Today TAB completes *file names*, and, since the
first-word change, also reserved words that begin a construct, builtins
and function names at the first word of a command (`tests/term-complete.sh`).
This goal turns that into a completion engine with three layers:
**what kind of word is under the cursor** (context), **where candidates
come from** (sources), and **who may add sources** (`complete`/`compgen`/
`compopt`, bash-compatible subset).

### What exists and what is missing (probed 2026-09-20 with a pty driver)

| Input, TAB at `|` | Today | Wanted |
|---|---|---|
| `ls "my fi|` (file `my file`) | nothing | `ls "my file"` — quote-aware word split |
| `ls my\ fi|` | nothing | `ls my\ file ` — escape-aware |
| `cd |` | lists files and dirs | directories only |
| `echo $HO|` | nothing | `$HOME` (variable names) |
| `pytho|` (first word) | nothing | executables from `$PATH` |
| `don|`, `fi|`, `esac|`, `els|`, `the|` | nothing | the closer/continuer, **when valid** |
| `for x i|` / `case x i|` | nothing | `in` |
| `if true; th|` | nothing | `then` |
| `echo x > a|` | files, dirs unmarked | files; dirs get `/` in the list |
| `kill -|`, `trap '' |`, `fg %|`, `unset V|` | file names | signals / signals / jobs / variables |
| `\` in a filename, `~user/`, `$VAR/x` | partly (`~/` only) | all three |
| a candidate list of 3000 entries | prints all | asks first ("Display all N?") |

Facts about the code that shape the design (all checked 2026-09-20):

- TAB is one `case '\t'` in `term_read()` (`term_read.c:184`). The editor
  holds only the **current line** (`term_cmdline`); earlier lines of a
  multi-line command were already handed to the parser, so "am I inside an
  `if`?" is not visible to the editor today.
- `struct parser` is a local object created by `parse_init()`, not a
  singleton, so a second parse over a string is possible; but
  `parse_error()` prints through `sh_msg()`, so a dry run needs a silent mode.
- Running shell code from inside the editor has a precedent: `prompt_show()`
  expands PS1 (which may contain command substitution) while `term_read()`
  is active.
- Data already there: `builtin_table[]`, `functions` (linked
  `union node`, name in `nfunc.name`), `parse_aliases`, the variable table
  (`var_search`/`var_hsearch`), `job_list`, `exec_hashtbl` (only the *hashed*
  commands, not all of `$PATH`), `sig_name()`, `expand_tilde_lookup()`.
- shish has **no arrays** (`a=(1 2)` is a syntax error), so bash's
  `COMP_WORDS`/`COMPREPLY` arrays need an equivalent (see Phase 5).
- Candidates are sorted once and de-duplicated after it.

### Design

```
 TAB ─▶ compl_words(line, pos)   split with quotes/escapes, find the word under
                                  the cursor, keep its raw and unquoted form
      ─▶ compl_context(words, pending)   classify → CTX_COMMAND / CTX_ARG(cmd, n) /
                                  CTX_REDIR / CTX_VAR / CTX_TILDE / CTX_JOB /
                                  CTX_IN / CTX_KEYWORD_POS(state)
      ─▶ compl_spec(ctx)         pick a spec: user-registered (`complete`) first,
                                  else a built-in default for that command/context
      ─▶ compl_generate(spec, cur, &set)   run the sources, filter by prefix
      ─▶ compl_apply(set)        common prefix, suffix, list, escape on insert
```

- **One candidate set** (`struct compl`): a `stralloc` arena plus an offset
  array (no per-name allocation), sorted once, de-duplicated after the
  sort; flags per set — `nospace`, `filenames` (quote/escape on insert,
  `/` for directories), `dirs_only`. The name/source of each candidate is not
  kept; kind is only needed for the trailing character, which a set-wide
  flag plus one `stat()` for the unique-match case already gives.
- **`compl_generate()` is a pure function** of `(line, pos)` that fills a set
  and prints nothing: TAB calls it, `compgen` calls it, and tests call it
  without a pty (Phase 0 adds `compgen --line 'LINE' [POS]`, a non-bash
  debugging switch that prints one candidate per line).
- **Defaults are specs in the same format as user specs**: the built-in
  knowledge ("`cd` takes directories", "`kill` takes signals or jobs") is a
  compiled-in table of `struct compspec` rows, so Phase 5's registry is
  "the same table, with more rows added at run time" and a user can override
  any default with `complete -r cd; complete -A file cd`.

`struct compspec` (Phase 3 defines it, Phase 5 makes it user-visible):

```c
struct compspec {
  const char* name;      /* command this applies to; NULL = default (-D), "" = empty line (-E) */
  unsigned actions;      /* CA_ALIAS | CA_BUILTIN | CA_COMMAND | CA_DIR | CA_FILE | CA_FUNCTION |
                            CA_EXPORT | CA_JOB | CA_KEYWORD | CA_SIGNAL | CA_USER | CA_VARIABLE |
                            CA_SETOPT | CA_HELPTOPIC | CA_RUNNING | CA_STOPPED ... */
  const char* words;     /* -W: word list, expanded at completion time, split with $IFS */
  const char* func;      /* -F: function name */
  const char* cmd;       /* -C: command (needs fork: not on WASI) */
  const char* filter;    /* -X: glob; matching candidates are removed */
  const char* prefix;    /* -P */
  const char* suffix;    /* -S */
  unsigned opts;         /* -o: default dirnames filenames noquote nosort nospace plusdirs */
};
```

### Phase 0 — refactor and test harness (no behaviour change, LOCKED: see Phase 5)

1. Split `term_complete.c` along the diagram above, one function per file as
   in the rest of `src/`: `compl_words.c`, `compl_context.c`,
   `compl_src_file.c`, `compl_src_names.c` (keywords/builtins/functions/
   aliases/variables/jobs/signals), `compl_set.c` (arena, sort, dedupe,
   common prefix), `compl_apply.c` (insert/list/redraw). `term_complete()`
   stays the public entry and becomes ~15 lines. Keep `WINDOWS_NATIVE`
   compiled out as today.
2. Introduce `struct compl` and make the existing file/keyword/builtin/
   function sources fill it. The de-dup becomes sort-then-uniq.
3. Add `compgen --line 'LINE' [POS]` (dev switch) and move the existing
   `tests/term-complete.sh` assertions to it; keep **a few** pty cases for
   the editor glue only (insertion, redraw, list), from a shared
   `tests/pty-drive.py` instead of the copy embedded in the test today.
   Gate: `tests/term-complete.sh` result unchanged before/after.

### Phase 1 — every reserved word at command position (the requested change)

Today the first-word list is `case do elif else for function if then until while`.
Add the rest so any keyword can be completed:

| Word | Offered at | Note |
|---|---|---|
| `done` `esac` `fi` `}` `)` | command position | closers; Phase 4 narrows to "only when one is open" |
| `else` `elif` `then` `do` | command position | continuers; Phase 4 narrows |
| `in` | **not** a command position: the word after `for NAME` and after `case WORD` | needs the previous words (Phase 2's splitter, or a 20-line special case first) |
| `{` `!` | command position | `{` needs a following blank (`{ ` is inserted) |
| `[[` , `time` | not in shish; do not offer |  |

Rule for this phase: offer the full set whenever the word under the cursor is
in command position and non-empty (bare TAB still lists files only). No
state tracking yet — Phase 4 adds it, and keeps this list as the fallback
when the tracked state offers nothing, so `fi<TAB>` can never be worse than
here. Tests: one assertion per word, plus `for x i<TAB>` → `in`.

### Phase 2 — quote- and escape-aware words; correct insertion

`compl_words()` replaces the "back to the previous blank" scan:

- Splits the line prefix into words honouring `'…'`, `"…"`, `\x`, `$(…)`/
  `` `…` `` nesting depth, and operators `; & | ( ) < > &&  ||`; each word
  keeps `raw` (as typed) and `cooked` (quotes removed) and the **open quote**
  at the cursor (`0`, `'`, `"`).
- Candidates are matched against `cooked`; insertion re-quotes according to
  the state at the cursor: unquoted → backslash-escape blanks/metacharacters
  (`my file` → `my\ file`); inside `"…"` → escape only `" $ \ ``; inside
  `'…'` → close the quote and reopen for a `'` (`'\''`). A unique match
  finishes the quote (`"my file" `), except with `nospace`.
- Directory part: expand `~`, `~user` (`expand_tilde_lookup`) and `$VAR` for
  the directory lookup only; the line keeps what the user typed (as `~/`
  does today).
- Trailing character rules in one place: dir (`stat`, follows symlinks) → `/`,
  file → space, `nospace` → nothing, inside an open quote → the closing quote.
- Listing: directories are shown with a trailing `/`; sorted with `strcmp`
  (C locale) — locale collation is out of scope; width by
  `mb_cols` once section 26 exists.
- First TAB inserts the common prefix; only if nothing was inserted (or on a
  second TAB) print the list, like bash; more than `COMPLETION_QUERY_ITEMS`
  (default 100) candidates asks "Display all N possibilities? (y or n)".
- Done (`fixes/429`): quote- and escape-aware word, escaped insertion, closing quote.

### Phase 3 — context and sources (what to complete where)

**Contexts** (from the word list; the classification is a `switch` on the
previous word / operator, not a parser):

| Context | Recognised by | Sources |
|---|---|---|
| command | first word; after `; & \| && \|\| ( ` ` { ! then do else elif if while until` | keywords (Phase 1), builtins, functions, aliases, `$PATH` executables (below) |
| command prefix | previous word is `command` `exec` `nohup` `env` `xargs` `time` `nice` `sudo` `builtin` `exec` | as *command*, one word later |
| redirection target | previous word matches `[0-9]*[<>]`, `>>`, `<&`, `>&`, `<>`, `>\|` | files; **no** `$PATH` |
| variable name | after `$`, `${`, `${#`, `unset`/`export`/`readonly`/`read`/`local`/`typeset` operands, and `NAME=` left of `=` | variables (`var_hsearch`); `$`/`${` insert braces only if a `}` context |
| assignment value | after `NAME=` | files (`x=~/pr|`) |
| tilde | `~foo|` | users via `expand_tilde_lookup`-style lookup (`getpwent` where libc has it; skip on dietlibc/WASI) |
| job | `%|` , operands of `fg bg wait kill disown` | `job_list`: `%1`, `%+`, `%-`, `%name` |
| signal | `kill -|`, `kill -s |`, `trap … |` | `sig_name()` table: `INT`, `SIGINT`, numbers |
| directory | operands of `cd pushd popd rmdir` (and `mkdir -p` parents) | directories only; `cd` also `$CDPATH` |
| option | word starting `-` after a builtin that has a `struct builtin_cmd.args` string | flag letters parsed out of `args` (`"[-lp] [[arg] signal_spec ...]"`); `--help` |
| `set -o`/`+o` | | option names from the `set` table (`builtin_set.c`) |
| `type`/`command -v`/`which`/`hash`/`help`/`unalias`/`alias` | | commands / commands / commands / commands / builtins / aliases |
| `in` (after `for NAME`, `case WORD`) | | the keyword `in` |
| default | everything else | files |

**`$PATH` executables** (new; nothing completes commands from `$PATH` today):
a cache keyed by the `PATH` string and each directory's `st_mtime`;
each entry is name only (no `stat` per file — `opendir` + `d_type`/`access(X_OK)`
lazily on first use of a prefix, then reuse); cache is dropped when `PATH`
changes or `hash -r` runs. Budget: first TAB on a `$PATH` of ~3000 commands
must stay under ~30 ms; measure (`How to measure` below). Entries already in
`exec_hashtbl` are a subset and add nothing.

**Defaults are `struct compspec` rows** (table above, one row per builtin
family), so the engine has a single dispatch path; per-row cost ≈ 40 bytes.

### Phase 4 — which reserved words are valid here (state across lines)

Goal: `fi<TAB>` only when an `if` is open; `then<TAB>` after `if list;`; `do<TAB>`
after `while list;` or `for … in …;`; `done<TAB>` inside a loop body;
`esac<TAB>` inside `case … in`; `else`/`elif` in a then-part; `}` inside `{`.

Three ways to know the open constructs, compared:

| | Idea | Multi-line | Same line | Cost/risk |
|---|---|---|---|---|
| A | mini-lexer over `pending + line[:cursor]` with a construct stack | needs `pending` (below) | yes | ~150 lines, independent of the parser; can drift from the real grammar (aliases that expand to keywords, `case` patterns, here-docs) |
| B | instrument the live parser: a global stack pushed/popped in `parse_if/loop/case/for/grouping/function` | yes, exact | **no** — tokens of the current line are not parsed yet | touches 6 parser files; still needs A for the current line |
| C | real parser dry run over `pending + line[:cursor]` with `P_COMPLETE` + silent errors; `parse_expect()` already receives the set of acceptable tokens (`toks`) | yes | yes, exact | needs silent `parse_error`, an EOF-at-cursor mode that returns the expected set instead of failing, alias-expansion side effects contained; ~120 lines in `src/parse/`, highest risk |

**Recommendation: A first**, C only if A's drift shows up in practice.

- `pending`: the editor keeps the text of the previous lines of the
  *current unfinished command* (`term_pending`, appended when a line is
  submitted while `prompt_number == 2`, cleared when the parser finishes a
  command or on ^C). No parser change; a few lines in `term_read.c`.
- The mini-lexer reuses `compl_words()` and adds a **construct stack**
  driven by the reserved word in each command position:
  `if`→IF_COND, `then`→IF_THEN, `elif`→IF_COND, `else`→IF_ELSE, `fi` pops;
  `while/until`→LOOP_COND, `for`→FOR_HEAD, `do`→LOOP_BODY, `done` pops;
  `case`→CASE_HEAD, `in`→CASE_BODY, `esac` pops; `{`→BRACE, `}` pops;
  `(`→SUBSHELL, `)` pops; `name()`/`function`→FUNC_HEAD. Words inside `case`
  patterns, quoted strings, `$( )` and here-doc bodies (`<<EOF` … `EOF`) are
  skipped, not interpreted.
- Valid-next table (the stack top decides):

| Top of stack | Command-position words offered |
|---|---|
| none / BODY states | starters: `if while until for case function { ! ( ` and commands |
| IF_COND, LOOP_COND | commands, plus `then` / `do` **only after a list terminator** (`;` `&` or newline) |
| IF_THEN | commands, `elif`, `else`, `fi` |
| IF_ELSE | commands, `fi` |
| LOOP_BODY | commands, `done` |
| FOR_HEAD | after `for NAME`: `in` or `do` (`;`/newline first) |
| CASE_HEAD | `in` |
| CASE_BODY | `esac`, patterns (no completion) |
| BRACE | commands, `}` |

- `alias unless=if`: if the first word of a command is an alias whose
  first word is a keyword, treat it as that keyword (one level, via
  `parse_aliases`).
- Fallback: when the valid set contains nothing matching the typed prefix,
  offer **all** reserved words anyway (Phase 1 behaviour), so a lexer error can
  never remove a completion that worked before.

### Phase 5 — extensibility: `complete`, `compgen`, `compopt` (LOCKED)

**LOCKED** (Roman, 2026-12-24): not to be implemented until Roman unlocks it by name. The plan, with its
tasks (including Phase 0's split of `term_complete.c`), is in `doc/complete-plan.md`.

### Phase 6 — usability polish (each independent, any order)

- Cycling: a second TAB with no unique prefix steps through the candidates
  (`menu-complete`), shift-TAB (`ESC [ Z`) goes back; toggle
  `COMPLETION_MENU=1`.
- `COMPLETION_IGNORE_CASE=1` (match, keep the candidate's case), a
  shell-variable substitute for readline's `completion-ignore-case`.
- Colour the list by type when `LS_COLORS`/`NO_COLOR` allow (dir, exec,
  symlink) — needs `lstat` per shown entry, only for lists ≤ the query
  threshold.
- `ESC ?` lists without inserting; `ESC *` inserts all matches (both readline).
- Paging of a long list at `LINES` rows (`--More--`).
- `WINDOWS_NATIVE`: a `FindFirstFile` source so the editor is not
  completion-less there; separator `\`, case-insensitive match.
- History-word completion (`ESC /` / `ESC .`, insert last argument) —
  belongs to the line-editor rewrite (see "Also open"), not here.

### Phase 7 — optional: exactness through the real parser (Option C)

Only if Phase 4's lexer produces wrong offers in practice (aliases expanding
to compound commands, here-docs, `case` inside `$(…)`): add `P_COMPLETE`
to the parser flags, a silent `parse_error()`, and make `parse_expect()`
record its `toks` argument and return when the cursor offset is reached;
`compl_context()` then asks the parser instead of the lexer. Measure both
against the same table before switching.

### Testing

- **Unit (no pty)**: `compgen --line 'LINE' [POS]` (dev switch, Phase 0)
  drives contexts and sources; table rows `line|pos|expected candidates`
  in `tests/term-complete.sh`, one `assert_equal` per row — hundreds of
  rows cost milliseconds.
- **Quote/escape matrix** (Phase 2): every combination of open quote ×
  special character in the name (`space ' " \ $ ` * ? [ ] ( ) ; & | < > ~ !
  newline tab`) — insert, then `eval` the result and compare with the
  file name; this is the only way to be sure the escaping is right.
- **State machine** (Phase 4): the valid-next table as a test, plus a
  random walk: generate a valid shell fragment, cut it at a random word boundary, and assert that the
  continuation's next keyword is among the offers.
- **`complete`** (Phase 5): every option, `-p` round trip
  (`complete -p | eval` reproduces the registry), `-F` with `COMP_*`,
  runaway function aborted by the guard, `$?` preserved, a `-F` that
  writes to stderr leaves the line intact (pty case), subshell isolation.
- **Editor glue** (pty, few cases): insertion, redraw after a list, cursor
  in the middle of a line (text after the cursor is kept and not
  considered), two-TAB list behaviour.
- **Fuzz**: random bytes as the line and a random cursor position under
  ASan+UBSan (the section 4 gate): `compl_words()` and `compl_context()`
  must never read outside `term_cmdline`.

### Size and cost (estimates; calibration: today's `term_complete.c` is
363 lines / ≈3 KB)

| Piece | Lines | Code |
|---|---|---|
| Phase 0-2: words, set, apply, quoting | ≈450 | ≈4 KB |
| Phase 3: contexts, sources, `$PATH` cache, defaults table | ≈500 | ≈5 KB |
| Phase 4: pending + construct stack | ≈200 | ≈2 KB |
| Phase 5: registry, `complete`/`compgen`/`compopt`, running `-F` | ≈600 | ≈6 KB (only with `ENABLE_COMPLETE`) |
| tests | ≈400 | — |
| **Total** | **≈2100 lines** | **≈11 KB without, ≈17 KB with Phase 5** |

The completer only exists in interactive builds; the `WITH_COMPLETE`
switch (default on with the line editor, off for the WASI/`-c` builds that
never read a tty) keeps a non-interactive build unchanged — verify with the
stripped-size comparison from section 15.

### Order of work (each step its own change with test and this file updated)

1. **Phase 1** first: it is the smallest visible change and needs no
   refactor (`term_complete.c` keyword list + `in` special case + tests).
2. **Phase 0**, then **Phase 2** (correctness first: quoting bugs make every
   later feature worse), then **Phase 3**.
3. **Phase 4** once Phase 3's word list exists (it reuses it).
4. **Phase 5** last of the core: everything before it is useful without it,
   and it is the one with the state-preservation risk.
5. Phases 6-7 as wanted.

### Risks and open questions

- **Arrays**: the `complete -F` protocol above is a scalar approximation.
  Existing bash completion scripts use `${COMP_WORDS[COMP_CWORD]}`,
  `COMPREPLY=( $(compgen …) )` and `local -a`; those will not parse in
  shish. Compatibility with the bash-completion package is **not** a goal;
  compatibility with the *idioms* in this section is.
- **Default builtins**: `complete`/`compgen` in `DEFAULT_BUILTINS` or
  `EXTRA_BUILTINS`? Decide from the measured size (≈6 KB, section 15.5 policy).
- **Correctness of the lexer vs. the parser**: Phase 4 accepts small drift;
  the fallback keeps it harmless. Track drift cases in `BUGS` as they are found.
- **`$PATH` scan cost** on slow/network directories: the cache is per
  directory mtime, but the first scan blocks the prompt; a soft limit
  (`COMPLETION_PATH_MAX`, default 5000 entries) and no scan of directories
  that are not `stat`-able within one call.
- **UTF-8** (section 26): candidate width in the listing and the insertion of a
  common prefix must not cut a multibyte character — use `mb_clen` when the
  common prefix is computed byte-wise.
- **Security**: `-W`/`-F` execute user-defined code on TAB; nothing typed at
  the prompt is ever `eval`ed by the engine itself. A file name that looks
  like `$(cmd)` must be inserted escaped (part of the Phase 2 matrix).
- **Interrupted long operations**: `opendir` on a hung NFS mount blocks the
  prompt; no fix planned (same in bash), note in the docs.

### How to measure

```sh
# candidate generation without a terminal (Phase 0 switch)
time (for i in 1 2 3 4 5; do build/x86_64-linux-gnu/shish -c "compgen --line 'p'" >/dev/null; done)
# $PATH scan, cold and warm
build/x86_64-linux-gnu/shish -c 'compgen --line "a" | wc -l; compgen --line "a" | wc -l'
# code size of the completer (interactive vs -c-only build), stripped
size build/x86_64-linux-gnu/CMakeFiles/libshell.dir/src/term/*.o build/x86_64-linux-gnu/CMakeFiles/libshell.dir/src/complete/*.o
```

---

## 21. Vi mode (`src/term/term_vimode.c`): gaps against vim/POSIX `set -o vi`

Tests: `tests/term-vi.sh`. `vi` is always on: there is no `set -o vi` / `set -o emacs` switch.

**Missing, roughly by how often they are used at a shell prompt**

- [ ] **Undo and repeat:** done `u` (again: redo), `U`, `.` (changes that stay in command mode; not a repeated insert such as `cwx<ESC>`); missing: `Ctrl-r` redo as its own key.
- [x] **History:** `[n]G`, `/pattern<CR>`, `?pattern<CR>` (shell patterns, `^` anchors), `n` / `N`, `+` / `-`, `#`.
- [x] **Editor hand-off:** `[n]v`, through `fc -e "${VISUAL:-${EDITOR:-vi}}"` (see BUGS `fc-editor-with-arguments`).
- [ ] **Motions:** done `|`, `%`, `_`, `-` / `+`, `g_`, `ge` / `gE`; missing: `H` / `L` / `M`, `{` / `}` / `(` / `)` (multi-line entries only).
- [ ] **Operators:** done `~`; missing: `g~` / `gu` / `gU`, `J` (join), `!`, `=`, `gq`.
- [ ] **Text objects:** done `iw` `aw` `iW` `aW`, `i"` `a"` `i'` `a'` ``i` a` ``, `i(` `a(` `ib` `i[` `i{` `iB` `i<` (also with `d c y`); missing: `it` / `at`, counts (`d2aw`).
- [ ] **Registers and marks:** named registers (`"ayw`, `"ap`), the numbered delete history (`"1p`), `m{a-z}` / `'x` / `` `x ``; there is a single unnamed yank register only.
- [ ] **Insert mode:** done `Ctrl-w`, `Ctrl-u`; `Ctrl-[` and `Ctrl-h` always worked; `Ctrl-v` (literal); missing: `o` / `O`, `gi`, `Ctrl-t` / `Ctrl-d` (indent), `Ctrl-o` (one command), `Ctrl-n` / `Ctrl-p` completion.
- [ ] **Visual mode:** `v` / `V` / `Ctrl-v` and their operators; nothing exists.
- [ ] **Search inside the line:** `*` / `#` (word under the cursor), `/` and `?` within the current line.
- [ ] **Counts:** done for `i a I A`, `p` / `P`, `~`; missing: a count for `.`.
- [ ] **Repeat find:** `;` / `,` work, but `t` repeated with `;` does not skip past the adjacent character the way vim does when `cpo` has no `;`.
- [ ] **Pending-state display:** no `-- INSERT --` / `-- NORMAL --` indicator, no cursor-shape change (`\e[2 q` block / `\e[6 q` bar), no display of a pending operator or count.
- [x] **Escape handling:** `$KEYTIMEOUT` (milliseconds, default 50) sets how long a lone ESC waits.
- [ ] **Multi-line entries:** history entries with embedded newlines are shown on one line; there is no line-wise `j` / `k` / `o` / `dd` inside them.
- [ ] **Wide characters:** columns are bytes, so `l` / `x` / `w` step through a UTF-8 sequence one byte at a time.
- [ ] **Options:** none of `set -o vi`, `EDITRC` / `inputrc`-style key rebinding, `bind`, or a `vi`-mode `KEYTIMEOUT` is honoured.

---

## 22. Also open

- **WASI build (`cfg-wasi`, `doc/wasm.md`) — builds and runs (Node, webassembly.sh).** `build/wasi/shish` is 248 KB and runs under Node's WASI
  (`--experimental-wasm-exnref`): 18 of 34 `tests/*.sh` pass unmodified,
  the rest need fork/external commands or job control. Open:
  - **webassembly.sh works** (Chrome 152, upload via `wapm upload`,
    2026-09-19). The module needs no WebAssembly exception
    handling (only the reactor build does). The interactive prompt there is untried.
  - **Web demo: a fully interactive shish on a page with xterm.js (designed 2026-12-09, not started).** Design, the
    decisions and the open points are in `doc/wasm.md`, "Interactive web demo (xterm.js): plan". Why webassembly.sh
    cannot do it: every stdin read there is a browser `prompt()`, one line at a time, no editing. Tasks in order,
    each ends with a test and a `ChangeLog` entry (host requirements, imports, line discipline, tests, shared
    task list with quickjs and the AI harness: `doc/wasi-host.md`):
    Tasks 1-4 (host core, terminal imports, line discipline, resize and interrupt) are done.
    5. [ ] **The page**: `web/term.html`, `term.js`, `shell-worker.js`; xterm.js plus the fit addon, SAB rings, a
       `coi-serviceworker` shim for cross-origin isolation, a visible message when `crossOriginIsolated` is false.
    6. [ ] **Demo content**: initial VFS (a few files and example scripts), a prompt, a short `help`, a clear message for
       external commands, a slim flavour (`-DLIBARCHIVE_ZSTD=OFF` etc., about 585 KB).
    7. [ ] **Browser matrix**: Chrome, Firefox, Safari: which exception-handling form the build emits
       (`wasm-objdump`) and who accepts it; Chrome-tools smoke test (screenshot, one command, one resize).
    8. [ ] **Publish**: add the files to `sites/shish/site.config.js` in the `rsenn` repo (the `github-pages` skill; no
       hand edit of `gh-pages`), link from `doc/wasm.md`, README and the landing page.
    9. [ ] **Share the host with the AI harness**: the harness's `wasm-bridge.js` has fds 0-2 only; switch it to
       `wasi-host.js` and update the harness's `JS-API.md` 8.6.
    Postponed: persistence (IndexedDB or OPFS), a no-SharedArrayBuffer fallback (asyncify or JSPI), Ctrl-Z, the
    No Emscripten and no xterm-pty: clang/wasi-sdk to WASI plus our own lean JS host (decided 2026-12-09,
    `doc/wasm.md` decision 1); keep `wasi-host.js` free of a run-time npm dependency (the 1000-line goal was lifted 2026-12-09,
    only the imports the module uses). Task 1 host core: built 2026-12-09 (`web/wasi-host.js`, `tests/wasi-host.test.js`, 18 headless tests pass under Bun; picked from four candidate
    implementations, decisions in `doc/wasi-host.md`); `tests/wasi-host-shish.test.js` (18 `-c` cases) and `tests/wasi-host-suite.test.js` (43 of 72 `tests/*.sh` pass on `build/wasi/shish.wasm`
    under the host; the rest need hard links, `kill`, file modes, `/proc/$$/exe`, a real `/bin/date` or the repo tree; triage: `param`,
    `builtin-read`, `builtin-sed`, `builtin-cp`, `builtin-rm`, `builtin-ls -RL` pass natively but not on wasi); done 2026-12-09: comments in `web/wasi-host.js` rewritten (block comments only, `comment-style`), blank line after every function
    body, `/dev/zero` and `/dev/urandom`, `scripts/wasi-host-sync.sh check|sync COPY [SHISH_DIR]` for the quickjs and AI harness copies,
    the six natively-passing scripts traced (no host bug: `dup2` is missing on wasi, see `BUGS`, and modes, hard links and `/bin/ln` do not
    exist). The 1000-line goal for the host (1.6k lines) is lifted. Task 2 done 2026-12-09: `-DWASI_TTY=ON` (`cfg-wasi-web`, `build/wasi-tty/shish-web.wasm`, `tcgetattr`/`tcsetattr` in
    `src/wasi/wasi_compat.h` call `wasi_tty.*`); only those 2 imports beyond preview1, default `shish.wasm` unchanged; interactive shish
    (prompt, `read`, `cat`, exit status, Ctrl-D) runs under the host: `tests/wasi-host-tty.test.js`. **Task 4 done 2026-12-09**: `wasi_tty.interrupted` polled at command and loop boundaries and in `sleep` (`src/eval/eval_interrupt.c`), Ctrl-C
    unwinds through subshells, `$(...)`, pipelines and functions (via `eval_exit`'s sh_async_exit chain) to the prompt with status 130, `trap INT`
    runs, `trap '' INT` ignores; the `ESC[8;R;Ct` report sets `term_size` (`$LINES`, `$COLUMNS`, `help`); `tests/wasi-host-tty.test.js` has 7 Worker
    tests. **Detour done: VFS persistence in IndexedDB** (host `snapshot`/`restore`/`rev`, `onPersist`, `web/wasi-host-idb.js`; unit tests plus a
    headless-Chrome save/relaunch/load check; the `rsenn` session was asked to wire it into `live.html`). **Done 2026-12-09 too**: the resize redraw (`term_redraw()`,
    only for a line that fits one row, the terminal reflows wrapped ones), the `dev` for fd 0-2 (the host already reported one `dev` and the
    character-device type, now tested), task 3 as `tests/web-tty.test.js` (13 screen tests with a small terminal model in
    `tests/wasi-host-tty-lib.js`; it found that the arrow keys did nothing on wasm32, fixed in `term_ansi`). Still open: a browser check of the
    whole page (`rsenn` session), Ctrl-C while an external or background job runs (none exist on wasi).
  - **Pipe fds between two hosts done 2026-12-10** (`inst.addPipe({read, write})`, `createHost({bell})`, `poll_oneoff` over several rings;
    `doc/wasi-host.md` 7.12, `tests/wasi-host-pipe.test.js`): the base for quickjs.wasm to spawn `shish-web.wasm` in a second Worker, plan in
    `../qjs-modules/doc/wasm-runtime-bridge.md`. The copy is `../quickjs/web/wasi-host.js` (`sh web/sync-wasi-host.sh`); change this file first,
    then sync. Open here: a non-tty guest's fd 0 as a pipe (needed for `spawn` with `stdin: 'pipe'`), a blocking pipe read is not interrupted by the
    tty interrupt flag, write subscriptions do not check free space.
  - **IN PROGRESS: WASIX spike (2026-11-24).** Question: does shish build with `wasixcc` (wasix-libc) and
    run interactively under `wasmer` / webassembly.sh (real tty via `tty_get`/`tty_set`, fork/exec)?
    Order: (1) install `wasixcc` via cargo + toolchain, (2) `cfg-wasix` helper, build, (3) run under wasmer,
    (4) drop the `wasi_compat.h` stubs that wasix-libc provides, (5) record result here and in `doc/wasm.md`.
    **Done so far:** `wasixcc` 0.4.7 (`cargo install wasixcc`, `wasixccenv download-all`) and a
    `cfg-wasix` helper plus `cmake/toolchain-wasix.cmake`; shish builds unmodified (`build/wasix/shish`,
    577 KB, `-DBUILD_SHFORMAT=OFF`). Findings: (a) `fork()` is declared only in the non-EH sysroot, so
    the build uses `WASIXCC_WASM_EXCEPTIONS=no` (wasm-opt asyncify does fork and `setjmp`), which also
    drops the `exnref` browser requirement; (b) `check_function_exists` probes die in the asyncify step
    (wrong-signature stub), so `cfg-wasix` pre-seeds `HAVE_MMAP_FUNC`/`HAVE_MUNMAP`; (c) CMake system name is
    `Linux`, so the `src/wasi/` stubs are not used. **Result (2026-12-03, branch `wasm-package`, `doc/wasix.md`):** both `build/wasi` and `build/wasix`
    compile with all builtins (`wasi` needed stubs for `chown`, `lchown`, `setpriority`, `mknod`, `system` and a `utmp.h`;
    `wasix` got `src/wasix/` with `setpriority`, `fchdir`, `mknod`, `utmp.h`, a `WASIX` flag in the toolchain file, a
    static-only zlib, a libarchive branch and a `buffer_putnspace.c` include fix). The WASIX `shish` runs under `wasmer`
    7.5.0 with real `fork()` (asyncify): pipelines, subshells, `&`/`wait`, `sha256sum`, `xz`/`gzip` round trips.
    The `wasi` binary runs there only with `wasmer run --v8` (the default compilers reject its legacy `try` instructions).
    **Published:** `scripts/wasmer-package.sh` builds the `.webc`; `rsenn/shish` 0.10.0, 0.10.1 and 0.10.2 are on
    wasmer.io (0.10.2 has working README links and the homepage). Run it: `wasmer run rsenn/shish`.
    **Open:**
    - [ ] the interactive prompt under `wasmer` (real tty via `tty_get`/`tty_set`, line editor) is untried;
    - [ ] `tests/*.sh` have not been run through `wasmer` on the wasix build (`ctest` in `build/wasix` runs the wasm
      binaries natively and fails): needs a `wasmer run` wrapper in the test registration, plus a skip list;
    - [ ] the fixes of `wasm-package` have no `fixes/NN-*.patch` and no `tests/fixed.sh` case yet (a build-only fix has
      nothing to assert at run time; say so in `tests/fixed.sh`);
    - [ ] `fork()` in WAMR and wasm3 through an own host, `tools/wasix-host/`: steps in `doc/wasix.md` (not started);
    - [ ] webassembly.sh cannot run the package: it pulls from wapm.io and runs plain WASI with Wasmer-JS 0.x, no
      `fork`; a newer in-browser runtime (wasmer.sh, Wasmer SDK) is untried;
    - [ ] the branch `wasm-package` is pushed (`origin/wasm-package`), not merged into `main`.
    Fallback for an interactive browser shell stays the own page (xterm.js + Worker + custom tty import), plan below.
  - [ ] External commands cannot run; a wasm-hosted "run this program" hook
    (webassembly.sh runs other `.wasm` commands by name) would need a
    host import, not an `execve`.
  - [ ] `tests/fixed.sh` hangs under WASI (job-control cases); needs a
    WASI skip list.

- [ ] **Path lib: PATH-style lists (`doc/path-lib.md` 5.7) — done, follow-ups open.**
  `path_listlen`/`path_listnext`/`PATH_LIST_FOREACH`/`path_search` are in; `exec_path`, `source` and `cd`
  (`$CDPATH`) use them, and `;` separates on every target (`:` too, except on Windows).
  - Regression coverage is `tests/lib/path_test.c` and `tests/fixed.sh` (list cases); there is no
    `fixes/NN` patch for the list change itself (`fixes/407` covers only `cp`/`ln`).
  - Behaviour changes to keep in mind: an empty element, including a leading `:`, is the current
    directory; `PATH`/`CDPATH` accept `;` on POSIX hosts as well.
  - Other `PATH` walkers not yet on the list API: `src/builtin/extra/builtin_which.c`,
    `src/exec/exec_hash.c`, `src/exec/exec_type.c` — move them to `path_search`/`PATH_LIST_FOREACH`.
  - `ctest` fails 42 of 195 (2026-10-17); 33 of them are the pty-run `sig*`/`kill4`/`bg` files (Phase 6), and
    the other non-signal files fail the same way at v0.10.0 (`async-p`) or only in the Release dev build and
    only by timing (`param-p:452`, `grouping-p:34`), so the earlier "43 failing" is not a list-change regression.
  - Not built or run for Windows (`cfg-mingw64`, `cfg-msys`): the `;`-only separator path is untested.
  - Sharing the library with c-utils and qjs-modules is open decision 7 in `doc/path-lib.md`;
    `qjs-modules/src/path-core.c` is a hand-made copy that can drift.

- [ ] **Lift shish's remaining hand-rolled path handling onto `lib/path` (plan, not started).** Each site below
  splits, joins or classifies a path by looking for `'/'` itself. One commit per site, each with a
  `tests/fixed.sh` case when behaviour changes; `path_test` covers the library side.
  - `src/builtin/builtin_cd.c:97` — "is this `.`, `..`, `./x`, `../x` or absolute" → path classifiers.
  - `src/builtin/builtin_command.c:51` — absolute/`./` test and join with `sh->cwd` → `path_isabs`, `path_cat`.
  - `src/builtin/core/builtin_dirname.c:33-37` — trailing-slash strip and last-component scan → `path_dirname`.
  - `src/builtin/core/builtin_cp.c:111`, `builtin_split.c:123` — last-component scans → `path_basename`.
  - `src/builtin/core/builtin_rm.c:140-143` — trailing-slash strip and "ends in `.` or `..`" refusal → path classifier.
  - `src/builtin/extra/builtin_dirstack.c:233` — `$HOME` prefix abbreviation to `~` → a `path_` prefix helper.
  - `src/history/history_init.c:57` — "append `/` unless present" → `path_cat`.
  - `src/term/term_complete.c:239` — dir/base split of the word under the cursor → `path_dirname`/`path_basename`.
  - Not path handling, leave alone: `awk_lex.c`, `sed_addr.c`/`sed_parse.c` (`/` delimits a regex), `builtin_expr.c`
    (division), `builtin_find.c:611` (`/` as an operand kind), `expand_tilde.c`/`parse_unquoted.c` (tilde-prefix syntax).

- [ ] **Lift c-utils' hand-rolled path handling onto its `lib/path` (plan, not started).**
  - `pathlist_get` in `ar-wrap`, `cc-wrap`, `cmake-run` and `msys-shell` still splits `PATH` by hand → `PATH_LIST_FOREACH`.
  - `exe-wrap`'s lookup does the same → `path_lookup`.
  - Programs using `path_lookup` were never linked or run after the duplicates were removed
    (blocked by the untracked `lib/stralloc/readclose_append.c`); do that first.

- [ ] **Lift qjs-modules' remaining path handling onto `src/path-core.c` (plan, not started).**
  - `quickjs-sockets.c` (~line 3013) scans for the last `'/'` itself → `path_basename`/`path_dirname`.
  - A few `'/'` checks in `src/qjsm.c` and the parts of `quickjs-path.c` not yet on the shared core.
  - Replace the hand-made `src/path-core.c` copy with the shared library once decision 7 of `doc/path-lib.md`
    is made.

- [ ] **Line-editing/terminal-abstraction/key-bindings rewrite** — a
  design-sized project inherited from the old `TODO` file, not a fixable
  bug. Minimal tab-completion (`src/term/term_complete.c`: filenames, plus
  keywords, builtins and functions at a command's first word) is the
  only piece of this done so far; its growth path (context, `$PATH`,
  `complete`/`compgen`) is section 20. UTF-8-aware editing (per-character cursor and
  backspace, display columns) is milestone M5 of section 26.

---

## 23. More utilities as builtins (plan only, nothing implemented)

Two prioritized lists of programs that are not builtins yet, each with size estimates, POSIX status, whether it can
be a filter, a category, and the source file it should share with its relatives:

- [ ] `doc/coreutils.md` (planned; the list is `coreutils.unimplemented`, `utils-unimplemented.txt` is the current one):
  done 2026-11-26: `chown chgrp seq stat`; start with the one-liners (`sync arch hostid yes tty nproc whoami
  logname printenv`, about 250 lines), then `tac truncate mkfifo nice nohup cksum`, then the text filters (`expand
  unexpand fold comm base64 base32`), then `pathchk du df` (`du` on `lib/walk`), and `dd od pr join csplit stty`
  last. By the standard-container value, after the one-liners: `du df dd base64 mountpoint flock setsid`.
- [ ] archives on libarchive (v3.7.7, already linked via `BUILTIN_LIBARCHIVE`/`BUILTINS=all`; the `compress`
  and `uncompress` family switches reuse the same table). Entry-based builtins that are `filter_drain()` citizens through resumable steps (`tar` since T1/T2):
  `tar` (`archive_write_set_format_pax|u_star|gnutar|v7`), `cpio` (`newc|odc|binary`), `zip`, plus an autodetect
  `extract`/`list` reader (`archive_read_set_format(NULL)` over the vendored readers). Credible first set:
  tar, cpio, zip; read-only extras free since they already compile in: 7z, ar, shar, mtree, xar, iso9660, rpm,
  cab, msdos. Constraints: `cmake/deps/BuildLibArchive.cmake` gates codecs only (`LIBARCHIVE_GZIP|BZIP2|LZ4|LZMA|ZSTD|LZO`
  → `LIBARCHIVE_NO_*`), no per-format toggles; all writers compose with the filter table (`-z -j -Z` free);
  zip writes traditional encryption only (check 3.7 notes before promising AES/zip64); 7z reads have no
  encrypted-7z support; cfg-wasi builds force all codecs on, keep that invariant.
- [ ] full plan for `tar` (chain plumbing, GNU options, rewrite ops) and the code `cpio`/`zip`/`unzip`/`pax` share
  (`src/archive/`, `arc_` prefix): `doc/tar-plan.md` (design) and section 23a below (tasks); tar is done.
- [ ] procps, Linux only: done `ps pgrep pkill skill snice free vmstat uptime`; left `pidwait pmap pwdx slabtop tload
  top w watch sysctl`. Gaps in what exists: `ps -x -a -C --sort` and `etime`; `stat` `Birth:`, `--printf`, `-t`,
  `-f`; `seq` floats; `free -s -c` (the delay is not implemented); `vmstat -m -d -t`; `skill -i`
  (interactive) is accepted and ignored; `pkill` option letters other than `-i -v -x` are accepted and ignored
  (`-signal`, `-f`, `-n`, `-o`, `-u`); `snice -t -u -p -c` filters are done, `-i` is not.
- [ ] `doc/util-linux.md` (80 entries from `util-linux.unimplemented`): Linux-only, mostly root-only, so every one is off
  by default behind its own `BUILTIN_<NAME>` and compiled only where the headers exist. Start with the scripting
  staples (`rev mcookie mesg setsid mountpoint fallocate flock namei isosize`), then the process wrappers
  (`chrt taskset ionice choom uclampset setarch`, `prlimit` on `ulimit`), then namespaces (`unshare nsenter pivot_root
  switch_root`, testable with `unshare -Ur`), then a shared `lib/coltab` table printer and the `ls*` listing tools.
  Not worth building: `su sulogin getty agetty fsck* mkfs.*`.

**Prerequisite** (section 5): the builtin map so a file can hold several builtins, and the per-builtin switches (Part B)
so each of them can be left out. Do not start a utility from either list before section 5 is done. `chown`, `chgrp`,
`du`, `hardlink` and `switch_root` start on `lib/walk` (section 12 item 1).

**Cross-cutting decisions to take first** (also in the "Open questions" of both documents):
- [ ] whether Linux-only builtins belong in the tree at all (the plan assumes a busybox-like single binary is the goal);
- [ ] `configure` checks and the `syscall()` fallbacks for calls without a libc wrapper (`ioprio_set`, `sched_setattr`,
  `pivot_root`), including dietlibc and musl, and keeping these files out of the Windows and wasm builds;
- [ ] tests as a normal user in a user namespace that skip themselves when the builtin or the privilege is missing.

## 23a. Archivers: the task list (design: `doc/tar-plan.md`; tar is done, cpio/zip/pax/ar are open)

Order is the order of work; a task needs only earlier ones. **Every task** is one commit with: a regression case
(`tests/fixed.sh` for a fix, the archiver's own `tests/builtin-<name>.sh` for a new option), a `fixes/NN-*.patch`, a
`ChangeLog` entry written before the commit, `BUGS`/`TODO.md` updated, POSIX `sh` tests (`dash -n`, `checkbashisms`),
and the `size` delta on `MinSizeRel` in the commit message ("S" below; docs-only tasks have none). Layout: `A*` =
`src/archive/` layer, `T*` = tar, `C*` cpio, `Z*` zip/unzip, `P*` pax, `O*` others. `src/archive/arc_*.c` are
one function each, `#if HAVE_LIBARCHIVE`, declared in `src/archive.h`. Test commands run through the built `shish`.

### Shared layer and tar (done)

`tar` is finished: tasks T0-T17 and A1-A11 are in `ChangeLog` (2026-12-16 and 2026-12-17) and `fixes/450-475`;
`doc/tar-plan.md` section 0 says what is there. Open tar defects are in `BUGS` (list `-C` lines, `-T` with operands, pax
with non-UTF-8 names, hard links stored as copies). What the cpio, zip and pax tasks below can reuse: `arc_names`,
`arc_sel`, `arc_add`, `arc_ext`, `arc_rewrite`, `arc_list_line`, `arc_err`, `arc_xform`.

### cpio (GNU cpio 2.15, POSIX `pax -x cpio`)

- [ ] **C1 `cpio -t` and `-i`** (`src/builtin/filter/builtin_cpio.c`, `BUILTIN_CPIO`): reads the stream (A1), operands are glob patterns
  (`arc_sel` with `wildcards=1, anchored=1`; `-f` inverts), `-d -m -u -v --no-absolute-filenames` via `arc_ext`, listing via
  `arc_list_line(CPIO_TV)`. Test: archives made with `/usr/bin/cpio -o -H newc|odc|crc` extract; `-it pat`. S. Deps: A6, A9, A10, T9.
- [ ] **C2 `cpio -o`**: **names come from the stream** (`arc_names`, `-0` NUL) -> `arc_add` (`recurse` off, cpio does not
  descend) -> `arc_io` write; `-H newc|odc|bin|crc|ustar|tar` (`archive_write_set_format_cpio_*`), `-v -L -a`. Test: `find d |
  cpio -o -H newc | cpio -it`; `/usr/bin/cpio -it` reads ours. S. Deps: C1, A4, A5.
- [ ] **C3 `cpio -p DIR`**: pass-through, no archive; `arc_add` entries are fed to `arc_ext` (decide in the task: direct, or through a
  `archive_write_open_memory` bridge if `arc_add` cannot hand entries over). Options `-d -m -u -l` (link). Test: `find . |
  cpio -pdm dest` equals `cp -a`. S. Deps: C2, A6.
- [ ] **C4 `cpio -F/-I/-O FILE`, `-H` default, `--quiet`, help omissions** (`-A`, `--rsh-command`, `-r` refused). Test: each, plus the
  `help_cpio` omission list. S. Deps: C3.

### zip and unzip (Info-ZIP zip 3.0, unzip 6.00)

- [ ] **Z1 `unzip -l -v -t -p ARCHIVE [member...]`** (`builtin_unzip.c`, `BUILTIN_UNZIP`): seekable file via `support_format_zip_seekable`,
  a pipe via `_streamable` (decided by `fstat`); `-l` via `arc_list_line(UNZIP_L)`, `-p` is `arc_ext` `to_unit`, `-t` reads
  every entry and checks. Test: `/usr/bin/zip -r a.zip d; unzip -l a.zip`, fields equal Info-ZIP's; `unzip -p a.zip d/a`; a
  corrupted byte makes `-t` fail with status 3 (Info-ZIP). S. Deps: A6, A9, T10c.
- [ ] **Z2 `unzip` extraction options**: `-d DIR -o -n -j -q -x PAT member patterns (wildcards)`; default asks nothing: an existing file
  is a refusal without `-o`/`-n` (Info-ZIP would prompt; documented). Test: each flag. S. Deps: Z1, A7.
- [ ] **Z3 `zip OUT files` basics** (`builtin_zip.c`, `BUILTIN_ZIP`): `-r -q -0..-9 -` with `OUT=-` streamed (data descriptors), the
  `arc_add` walker with `recurse` by `-r`. Test: `/usr/bin/unzip -l` reads ours, `-t` is clean. S. Deps: A5, A2, T2.
- [ ] **Z4 `zip` selection**: `-x PAT.. -i PAT.. -@` (names from stdin via `arc_names`), `-j` junk paths (`arc_name_xform`), `-y` symlinks as
  links. Test: `find . | zip out -@`. S. Deps: Z3, A3, A4, A7.
- [ ] **Z5 `zip -u -f -d -m`**: update, freshen, delete, move through `arc_rewrite`. Test: each, original kept on error. S. Deps: Z4, A11.
- [ ] **Z6 `zip -P`/`unzip -P` traditional encryption and the omissions**: libarchive writes traditional only; AES is read-refused with a clear
  message; `-e`, `-c`, `-F`, split, SFX in `help_*`. Test: `-P pw` round trip with `/usr/bin/unzip -P pw`. S. Deps: Z2, Z5.

### pax (POSIX.1-2024)

- [ ] **P1 tests first**: `tests/builtin-pax.sh` written from the POSIX page for list, `-r`, `-w`, `-rw`, `-x pax|ustar|cpio`, `-s`, `-n`, `-k`,
  `-p`, `-d`, `-H -L`, `-c`, exit statuses; skips what is not yet built. No code. Deps: T12.
- [ ] **P2 `pax` list/read/write** (`builtin_pax.c`, `BUILTIN_PAX`): over A1, A2, A3, A5, A6, A9; `-x` picks the writer
  (`pax`->`pax`, `ustar`, `cpio`); operands are patterns (read) or files (write); `-f -b -v -c -n -k -d -H -L -t -u`. Test: P1's cases.
  S. Deps: P1, T9, T11a, C2.
- [ ] **P3 `pax -rw DIR` copy**: same bridge as C3. Test: copy a tree, compare with `cp -a`. S. Deps: P2, C3.
- [ ] **P4 `pax -s`, `-p string`, `-X`, `-i` (refused)**: `-s` shares the ERE substitution of T17. Test: `-s ',^d/,e/,'` read and write. S. Deps: P3, T17.

### Others

- [ ] **O1 `ar`** (`builtin_ar.c`): `ar t|x|r|d|q|p`, `-v`, `s` accepted, `archive_write_set_format_ar_svr4` + `arc_rewrite` for `r`/`d`. Target
  GNU ar. Test: round trip with `/usr/bin/ar`. S. Deps: A11, A6, A9.
- [ ] **O2 read-only formats through `tar`/`zip`**: a fixture per format (7z, iso9660, mtree, rar, xar, cab, lha, rpm) and `tar -tf fixture`;
  a sentence in `help_tar`. Test: lists match `bsdtar -tf`. No new builtin. Deps: T1.

### seek builtin (LOCKED: needs a project maintainer decision; do not implement)

- [ ] **Idea.** A standalone `seek` builtin that groups seek and tell under one name instead of overloading `read`: `seek FD OFFSET`
  seeks (same `@`/`^`/sign grammar as `read -S`), `seek FD` with no offset prints the current logical position (same rule as
  `read -T`). Mirrors dd's `skip`/`seek`.
- [ ] **Why locked.** It overlaps with `read -S`/`read -T`: a read option pair plus a `seek` builtin is redundant unless the maintainer
  prefers the standalone builtin (or wants the feature moved there and the `read` options dropped). The maintainer decides which
  surface is canonical.
- [ ] **Would touch.** New `src/builtin/builtin_seek.c`, a line in `src/builtin/builtins.map`, a row in `builtin_table.c`,
  `src/builtin.h`, the help table, tests, a `fixes/` patch, a `ChangeLog` entry. Reuses the lseek/logical-position code of
  `read -S/-T` (factor it into a shared helper in `src/fd/` if both exist).
- [ ] **Questions for the maintainer.** (a) keep `read -S/-T` and add `seek` alongside, or replace the `read` options with `seek`;
  (b) if added, does `seek` with no arguments default to stdin like `read`; (c) is `seek` documented as a shish extension (yes, same
  rule as `read -S`).
- [ ] **Dependency.** Decide after `read -S/-T` has landed and been used, so the maintainer sees real usage first.

Counts: shared layer A1-A11 = 11 tasks (A7 also carries T10d); tar = 27 (T0-T9, T10a-c, T11a-d, T12, T13a-e, T14-T17); cpio 4;
zip/unzip 6; pax 4; others 2. Total 54 commits.

---

## 24. More `EXTRA_BUILTINS`: POSIX utilities real scripts call most, still external

**Not started; this section is the candidate list.** The rationale is the same as for `cp`/`mv`: a
builtin is free where an external binary already exists (it only wins the `PATH` lookup +
`fork`+`exec`) and a real capability where none does (WASI, a from-scratch container,
`-DLINK_STATIC=ON` single-file image).

**Evidence.** A histogram of every command word bash actually dispatched across a large corpus of
real-world shell scripts (`../plot-cv/shell-commands-histogram.txt`, 3545 distinct names), filtered to
POSIX.1-2024 utilities that are still not shish builtins:

| Count | Utility | Count | Utility | Count | Utility |
|---|---|---|---|---|---|
| 794 | `diff` | 73 | `dd` | 12 | `nohup` |
| 412 | `tput` | 37 | `chown` | 10 | `nice` |
| 267 | `getconf` | 29 | `du` | 10 | `fold` |
| 228 | `cmp` | 26 | `od` | 8 | `tty` |
| 75 | `bc` | 20 | `df` | 6 | `mkfifo` |
| 19 | `comm` | 5 | `join` | 4 | `expand` |

(`seq`, `install`, `dir`, `yes`, `stat`, `groups`, `arch`, `stty`, `sum`, `sync`, `nproc`, `truncate`,
`fmt`, `base64`, `mknod` appear at similar frequencies but are **not** POSIX utilities, so they stay
out of scope per the "design spec is POSIX" rule.)

- [ ] **`diff`**: real value (794 uses) but by far the biggest: a line diff needs an LCS/Myers engine,
  closer in scope to `text/dfa` than to one `builtin_*.c`; give it its own `text/diff/` the way `sed`
  got `text/sed/`, and its own section if it is picked up.
- [ ] **System/identity utilities** (`du`, `df`, `dd`, `nice`, `nohup`, `tty`; `chown` is done): individually small
  (mostly one syscall plus formatting) but only pay off where `fork`+`exec` of the real one is
  unavailable.
- [ ] **Niche/legacy** (`getconf`, `cmp`, `bc` (non-trivial), `comm`, `fold`, `mkfifo`, `join`, `expand`,
  `od`, `pr`, `cksum`, `tsort`, `csplit`, `pathchk`, `chgrp`): candidates, not a near-term plan; no
  per-utility sizing has been done. The sized schedule for the ones in section 25 is there.
- [ ] Known gaps in the builtins that already moved: `sort` keeps everything in memory and compares bytes (no locale collation); `tail -f` follows one
  file; `split` has the POSIX options only.

No file layout, option sets, or size estimates have been worked out for any of these yet: that is the
next step once one is picked up (POSIX page -> option table -> LOC estimate -> `BUGS` entries for any
deliberately omitted option).

---

## 25. The remaining POSIX utilities as optional `EXTRA_BUILTINS`

- [ ] The 11 utilities still to write (schedule below), after the two shared-code extractions.

Utilities from the POSIX utilities volume that are not builtins yet. None is needed by the shell itself,
so **this waits until the main quest is done.** Each one is opt-in (`BUILTIN_<NAME>`,
`cmake/Builtins.cmake`, off by default), lives in `src/builtin/extra/builtin_<name>.c`, follows its POSIX
page as the design specification (<https://pubs.opengroup.org/onlinepubs/9799919799/utilities/>; a
missing option is a `BUGS` entry with a repro), uses `lib/` instead of libc stdio/string, and comes
with `tests/builtin-<name>.sh` and a `help_<name>` text.

### Schedule, simplest and smallest first

Complexity: **1** one syscall or one loop, **2** a small parser or a few options, **3** real algorithm
or state, **4** terminal / `/proc` / many output formats, **5** layout engine. Lines are C lines for
the builtin alone, calibrated on what exists (`tee` 95, `mkdir` 105, `wc` 165, `ls` 274, `xargs` 319,
`touch` 326 with its date parser); tests add roughly the same again.

| # | utility | cx | lines | total | what it takes |
|---|---|---|---|---|---|
| 1 | `mkfifo` | 1 | ~45 | ~45 | DONE 2026-12-23 (`core/builtin_mkfifo.c`, `-m` uses `chmod_symbolic`); the mode parser is not yet in `lib/` |
| 2 | `nice` | 1 | ~55 | ~100 | `nice(2)`, then `exec_command()`; only the increment parsing (`-n`, and the obsolescent `-10`) |
| 3 | `nohup` | 2 | ~70 | ~170 | ignore `SIGHUP`, redirect stdout/stderr to `nohup.out` if they are terminals, `exec_command()`; exit 126/127 |
| 4 | `renice` | 2 | ~80 | ~250 | `setpriority(2)` over `-p`/`-g`/`-u` ID lists; no exec; `-n` is required in POSIX.1-2024 |
| 5 | `pathchk` | 2 | ~90 | ~340 | `pathconf(3)` limits, `-p` portable-character check, `-P` empty/leading-hyphen check |
| 6 | `du` | 3 | ~140 | ~480 | `lib/walk` (section 12 item 1); `-a -s -k -x -H -L`, hard links counted once (`st_dev`/`st_ino` set) |
| 7 | `fuser` | 4 | ~130 | ~610 | Linux only: scan `/proc/*/fd`, `cwd`, `root`, `maps`; `-c -f -u`; not portable, no test on other systems |
| 8 | `more` | 4 | ~220 | ~830 | raw-terminal pager on `src/term/` (`term_init`, window size, `SIGWINCH`); commands `q space enter /pattern`; not a filter |
| 9 | `od` | 4 | ~260 | ~1090 | `-A -j -N -t` (a c d f o u x, sizes), `-v` duplicate folding, the obsolete `-b -c -d -o -s -x` aliases, address radix |
| 10 | `ps` | 4 | ~300 | ~1390 | Linux only: `/proc/*/stat`+`cmdline`, `-o` column formats, `-e -a -A -f -l -p -t -u -U -G -g -d`, tty name mapping |
| 11 | `pr` | 5 | ~320 | ~1710 | pagination, headers/footers, `-column`/`-m` multi-column layout, `-e -i -n -o -w -f -F -l -h -s -t -d -r -a` |

**About 1,700 lines for the 11 utilities still to write** (about twice that with tests). Stop after `renice`,
or after `du`, unless a real use appears.

### Not planned

- **`rmdel`** and the other SCCS utilities (`admin delta get prs sact sccs unget val what`): SCCS is
  obsolescent and dropped from newer POSIX editions. `rmdel` alone would need the whole SCCS file
  format (`admin`, `get`, `delta`, weave parsing): **1,500+ lines** for a version-control system
  nobody uses. Out of scope, like `lex`, `yacc` and `c99` (`CLAUDE.md`, "Design specification for
  builtin utilities").

### Shared code to extract first

Do these two before the utilities that need them; each removes a duplicate:

1. **mode-string parser** (`chmod`, `mkdir`, `mkfifo`): now inside `builtin_chmod.c`/`builtin_mkdir.c`, move to `lib/`.
2. **wrapper helper** for "set something up, then `exec_command()` the rest" (`env`, `nice`, `nohup`, and
   `xargs`/`timeout` already do it by hand): about 30 lines around `exec_hash()` + `exec_command()`.

Filters (`head uniq paste cut tr nl tail`, already builtins) use `src/builtin/builtin_filter.[hc]` (`filter_in`,
`filter_ops`: declarative `opts/size/option/setup/step/finish`, see the comment in the header) so they can join filter chains (section 19); `tail -f` and `more` cannot chain.

---

## 26. Optional UTF-8 support (`WITH_UTF8`, off by default)

**Started for the filter builtins only (2026-09-27/10-06); the shell proper is untouched.** Done, with a different
shape than the `mb_*` API below: a runtime check `sh_utf8()` (`src/sh/sh_utf8.c`, `u8locale()` on `LC_ALL`/`LC_CTYPE`/
`LANG`, no compile-time switch, so M1's locale detection exists) and the strict code point functions in
`lib/utf8.h` (`u8decode`, `u8encode`, `u8charlen`, `u8count`, `u8skip`, `u8fromu16`, `u8tou16`, and
`text_charlen/charcount/charskip(utf8, ...)`; `tests/lib/utf8_test.c`). Users: `wc -m/-L`, `tr`, `paste`, `cut`
(`-n` keeps characters whole), `uniq`. Area E is therefore partly done (`wc`); Windows `glob()` returns UTF-8.
Still open: areas A, B, C, D, F, G below, `expr`/`grep`/`sed`/`awk` (`DFA_UTF8`, M7), and `WITH_UTF8` itself
(`USE_UTF8` in `CMakeLists.txt` is declared, `OFF`, and read by nothing). Decide first whether the shell side keeps
the `mb_*` plan with a compile-time switch or follows the runtime `u8*`/`text_*` shape the filters use; the
`mb_*` names below map onto `u8charlen`/`u8count`/`u8skip` (`mb_clen`, `mb_len`, `mb_off`). The rest of this
section is the original plan. shish is byte-oriented and
never calls `setlocale`, i.e. it is always in the POSIX locale, which is
what POSIX requires (bytes, C locale: section 10). This goal adds *character*
semantics for a UTF-8 locale (`LC_ALL=C.UTF-8`) as a compile-time option;
the default build stays C-locale-only and must not grow.

### What "UTF-8 as POSIX specifies it" means for a shell

In a locale whose charmap is UTF-8 a *character* is one UTF-8 sequence.
The places where POSIX makes the shell care:

- `${#param}` is a length in characters. (Measured 2026-09-19 with
  `x=é; echo ${#x}`: bash, zsh, ksh, busybox ash give 1 under
  `LC_ALL=C.UTF-8`; dash gives 2; shish gives 2.)
- Pattern matching — `?`, `[...]` members and ranges, and the stepping of
  `*` — in `case`, `${p#pat}`/`${p%pat}`/`##`/`%%`, and pathname expansion.
- IFS characters (field splitting, `"$*"`'s first-*character*-of-IFS
  separator, `read`). POSIX 2.6.5 defines IFS in terms of "the byte
  sequences that form the characters", so a multibyte IFS character is
  one separator, not several.
- Utilities' own character semantics: `wc -m`/`-L`, `expr :` and the regex
  utilities (section 10). **`printf` is not in this list**: POSIX.1-2024
  `printf` says `%c` prints the *first byte* of the argument and has no
  multibyte provision for `%s` precision either (bytes), so it stays
  bytewise (verified 2026-09-19); bash's character behaviour is an
  extension, not a model.
- The interactive line editor: cursor keys, backspace and redraw are per
  character, with display columns ≠ characters for wide/combining ones.
- Locale switching: `LC_ALL`, `LC_CTYPE`, `LANG` are shell variables whose
  assignment changes the shell's own behaviour.

What does **not** change: lexing, parsing, quoting, names, arithmetic,
redirections, job control. Every non-ASCII byte in UTF-8 is ≥ 0x80, so a
multibyte character never contains an ASCII shell metacharacter, and the
`\`-escape marker (one byte) protecting a lead byte is harmless (add a
test: `echo \é '*é*'`). Nothing in `lib/buffer`, `lib/stralloc`,
`lib/str`, `lib/byte` needs to change either: they are byte containers,
and `str_len()`/`byte_*` stay the right thing for sizes and allocation.

**So it is not only `${#x}` and range indexing**, but it is also not a
rewrite. Seven areas, listed by how invasive they are:

| # | Area | Sites | Invasiveness |
|---|---|---|---|
| A | language-visible expansions | `expand_param.c` (7 sites), `"$*"` separator | small |
| B | pattern matching core | `lib/path/path_fnmatch.c` (one function serves `case`, `%`/`#`, and our regex bracket sets) | moderate, one file |
| C | pathname expansion | `wordlist_glob.c` calls the **libc** `glob()` | policy decision (below) |
| D | IFS with non-ASCII characters | `wordlist_cat.c`, `wordlist_glob.c`, `builtin_read.c` | small, rare case |
| E | builtins | `builtin_printf.c`, `builtin_wc.c`, `builtin_expr.c`/`lib/dfa` | small each |
| F | line editor | `src/term/*` (906 lines, ~10 files) | **largest** |
| G | locale detection/switching | `sh_init.c`, `var_setsa.c` (the `RANDOM` special-case is the precedent) | small |

### Compile-time and runtime switches

- `src/features.h` already carries `WITH_*` toggles (`WITH_PARAM_RANGE`);
  add `WITH_UTF8` (default 0). CMake: `option(ENABLE_UTF8 ... OFF)` →
  `-DWITH_UTF8=1`; autotools: `--enable-utf8`.
- Runtime: even a `WITH_UTF8=1` binary is byte-wise unless the locale
  says otherwise. `mb_utf8` is 1 iff the effective `LC_CTYPE` (POSIX
  order: `LC_ALL`, else `LC_CTYPE`, else `LANG`) has a `.UTF-8`/`.utf8`
  charmap suffix, case-insensitive. shish decides this itself from the
  variables; it does **not** need libc's `setlocale` for its own logic,
  so it also works on dietlibc and mingw.
- Hooks: `sh_init()` (initial environment) and `var_setsa.c`/`var_unset.c`
  when the name is one of the three (same shape as the `RANDOM` case at
  `var_setsa.c:36`). **Risk:** temporary command-prefix assignments
  (`LC_ALL=C.UTF-8 wc -m`) may bypass `var_setsa`; verify with a test
  before trusting the hook.

### API (`lib/mb.h`, prefix `mb_`) — shaped like the byte code it replaces

Design rule: the non-UTF-8 code is the reference; the API is bent to fit
it, not the other way round. Two consequences:

1. Step functions return a **byte length to add/subtract**, so an
   existing byte loop keeps its shape: `i++` becomes
   `i += mb_clen(v + i, vlen - i)`, `i--` becomes `i -= mb_plen(v, i)`.
   In a byte build those are the constants `1`, and the compiler emits
   the same code as before.
2. There is **one** `#if WITH_UTF8` — in `lib/mb.h`, whose `#else` branch
   defines every function as a byte version (`static inline`, arguments
   evaluated once). Call sites carry no `#ifdef`; only code whose logic is
   structurally different in UTF-8 (bracket-member decoding in
   `path_fnmatch`, multibyte input assembly in the editor) gets an
   explicit `#if WITH_UTF8` block next to its byte version.

```c
#if WITH_UTF8
extern int mb_utf8;                                   /* 1 while the locale is UTF-8 */
void   mb_locale(void);                               /* re-read LC_ALL / LC_CTYPE / LANG */
size_t mb_clen(const char* s, size_t n);              /* bytes of the char at s; never 0 (n == 0 gives 1) */
size_t mb_plen(const char* s, size_t pos);            /* bytes of the char ending at s+pos; pos > 0 */
size_t mb_len (const char* s, size_t n);              /* characters in n bytes */
size_t mb_off (const char* s, size_t n, size_t chars);/* byte offset after `chars` characters, clamped to n */
size_t mb_cols(const char* s, size_t n);              /* display columns of n bytes (optional: needs width table) */
size_t mb_get (const char* s, size_t n, unsigned long* cp); /* decode: bytes consumed (>= 1), code point in *cp */
#else  /* byte versions: 1, 1, n, min(chars, n), n, (*cp = (unsigned char)*s, 1) */
#endif
```

`mb_clen` never returns 0 because the existing suffix loops visit
`i == vlen` (the empty suffix) and rely on stepping past it. Every
`mb_*` function starts with `if(!mb_utf8)` and returns the byte answer,
so a `WITH_UTF8=1` binary under `LC_ALL=C` behaves identically to the
default build. `mb_put` (encode) is deliberately left out until
something needs it (`printf '\u'` is not POSIX).

Policies (decide once, test once):

- Invalid, overlong, truncated-at-end-of-buffer, surrogate (D800-DFFF)
  or > U+10FFFF sequences: **each offending byte is one character**
  (width 1, code point = the byte value). Matches what bash does.
- A combining mark is a character of its own (`${#x}` counts it), as in
  bash; no grapheme clustering.
- Ordering (`ls`, glob results) stays byte order; for valid UTF-8 that
  equals code-point order, which is what `C.UTF-8` collation is (glibc
  documents this; verify). No `strcoll`.
- Non-ASCII `[:alpha:]`/`[:upper:]`… : **out of scope for the first pass**,
  classes match ASCII only (documented deviation). Optional later, only
  where libc can answer (`iswctype` after `setlocale`): glibc and musl.

### What the spec text says (POSIX.1-2024, read 2026-09-19)

| Statement | Where | Consequence here |
|---|---|---|
| `${#parameter}`: "the length in characters of the value of parameter" | 2.6.2 | `mb_len` in a UTF-8 locale; bytes in POSIX locale |
| IFS: "byte sequences that form the characters" | 2.6.5 | a multibyte IFS character is one delimiter |
| `"$*"`: fields joined by "the first character of IFS" | 2.5.2 | `mb_clen(ifs)` bytes, not `ifs[0]` |
| pattern matching: `?` one *character*, bracket members are characters | 2.14 | area B |
| POSIX locale = 256 single-byte characters, UTF-8 never mandated | 6.2 | a bytes-only shish is conformant; this whole goal is optional |
| `printf %c`: "first byte", no multibyte text for `%s` precision | printf | **no change** (see risks) |
| `wc -m`: number of characters; `-c` bytes | wc | area E |
| `LC_ALL` > `LC_CTYPE` > `LANG` precedence, null = unset | 8.2 | `mb_locale()` |

### `mb_*` algorithms (no libc, no `wchar_t`)

**What is a valid sequence** — the Unicode "well-formed UTF-8" table; the
whole validator fits in one `switch` and needs no `scan_utf8`:

| First byte | Length | 2nd byte | 3rd, 4th |
|---|---|---|---|
| 00-7F | 1 | — | — |
| C2-DF | 2 | 80-BF | — |
| E0 | 3 | **A0**-BF | 80-BF |
| E1-EC, EE-EF | 3 | 80-BF | 80-BF |
| ED | 3 | 80-**9F** (no surrogates) | 80-BF |
| F0 | 4 | **90**-BF (no overlong) | 80-BF ×2 |
| F1-F3 | 4 | 80-BF | 80-BF ×2 |
| F4 | 4 | 80-**8F** (≤ U+10FFFF) | 80-BF ×2 |
| 80-BF, C0, C1, F5-FF | invalid | — | — |

`mb_clen(s, n)`: if `!mb_utf8 || n == 0 || s[0] < 0x80` return 1; look up
the row; if fewer than `len` bytes remain or a continuation byte is out
of its range, return 1 (**each byte of an invalid or truncated sequence is
its own character**); else return `len`. Noncharacters (U+FFFE, U+FDD0..)
are valid, like glibc. This makes `scan_utf8` (which accepts surrogates
and > U+10FFFF, see below) unnecessary for lengths; it is only useful for
`mb_get`'s code-point value, and a 15-line shift/or over the validated
bytes does that too — so **no c-utils code has to be imported** unless
`fmt_utf8` (encoding) or the width table is wanted.

`mb_plen(s, pos)` (character ending at `s+pos`, `pos > 0`): `k = pos-1`;
while `k > 0 && pos-k < 4 && (s[k] & 0xC0) == 0x80` do `k--`; if
`mb_clen(s+k, pos-k) == pos-k` return `pos-k`, else 1. (`n = pos-k`
makes a sequence that would extend past `pos` count as truncated.)

`mb_len(s, n)`: `for(i = c = 0; i < n; c++) i += mb_clen(s+i, n-i);`
`mb_off(s, n, chars)`: same loop stopping after `chars` steps, clamped to `n`.
`mb_cols(s, n)`: sum of `wc_charwidth(cp)` per character, 1 for invalid
bytes, 0 for combining marks (M6 only).

**Property tests** (`tests/dev/mb-fuzz.c`, dev-only, ASan+UBSan, before
M2 lands): for random byte strings up to 64 bytes over the alphabet
{ASCII, 80, 8F, 9F, A0, BF, C0, C2, E0, E2, ED, F0, F4, F5, FF} (dense in
boundary cases): (1) walking forward with `mb_clen` and walking backward
with `mb_plen` give the **same boundaries**; (2) `mb_len` equals the
number of forward steps; (3) `mb_off(s, n, mb_len(s, n)) == n`; (4) each
step is ≥ 1 and never passes `n`; (5) for strings that are valid
UTF-8 (per `iconv -f UTF-8 -t UTF-8` on the host, or Python's decoder in
the driver script) `mb_len` equals the code-point count; (6) with
`mb_utf8 = 0` every function returns the byte answer.

**Locale detection** (`mb_locale()`): value = `LC_ALL` if set and non-empty,
else `LC_CTYPE` if set and non-empty, else `LANG` if set and non-empty,
else `""`. Format is `language[_territory][.codeset][@modifier]`: take
the text after the first `.` up to `@` or the end, remove `-` and `_`,
compare case-insensitively with `utf8`. Table: `C.UTF-8`, `en_US.utf8`,
`de_DE.UTF-8@euro` → on; `C`, `POSIX`, `""`, `en_US`, `en_US.ISO-8859-1`,
`en_US.UTF-16` → off. Cost: three `var_get` calls, done only when one of
the three variables changes (hook) and once at start-up. No `setlocale`.

### Per-site sketches (byte build = the existing code, unchanged)

`expand_param.c` — the removal loops already index bytes in `v[0..vlen]`;
only the step changes:

```c
/* %  (smallest suffix): today  for(i = vlen - 1; i >= 0; i--) */
for(i = vlen - mb_plen(v, vlen); ; i -= mb_plen(v, i)) {   /* mb_plen(v,0) not called: */
  if(path_fnmatch(sa.s, sa.len, v + i, vlen - i, 0) == 0) break;
  if(i == 0) { i = -1; break; }                            /* keeps the "no match" result */
}
/* %% (largest suffix): today  for(i = 0; i <= vlen; i++) */
for(i = 0; i <= vlen; i += mb_clen(v + i, vlen - i))       /* clen(…,0) == 1 steps past the end */
/* #  (smallest prefix): today  for(i = 1; i <= vlen; i++) */
for(i = mb_clen(v, vlen); i <= vlen; i += mb_clen(v + i, vlen - i))
/* ## (largest prefix):  today  for(i = vlen; i > 0; i--) */
for(i = vlen; i > 0; i -= mb_plen(v, i))
```

`S_STRLEN`: `wordlist_cat(wl, lstr, fmt_ulong(lstr, mb_len(v, vlen)), …)`.
`S_RANGE` (`${v:off:len}`, characters like bash): `nc = mb_len(v, vlen);
r = limit(&r, 0, nc); o = mb_off(v, vlen, r.offset);
e = o + mb_off(v + o, vlen - o, r.length);` then `wordlist_cat(wl, v + o, e - o, …)`.
`"$*"`: `sep = ifs[0] ? mb_clen(ifs, str_len(ifs)) : 0` and append
`sep` bytes (0 = no separator; an empty IFS is fixed, `fixes/292`).

`path_fnmatch.c` — three changes, each behind the shared `mb_*` names:
`?` consumes `mb_clen(str, len)` bytes; the `*` backtrack advances the
subject start by `mb_clen` instead of 1 (so it never resumes inside a
character); a bracket member/range endpoint is read with `mb_get` from
the pattern and the subject character is read with `mb_get`, then
`lo <= cp && cp <= hi` (in a byte build the same comparison happens on
`unsigned char`, which is exactly today's code). Literal runs stay a
byte compare — correct because UTF-8 is a prefix code. `[[:class:]]`
uses the ASCII tables for cp < 0x80 and *never matches* above it (first
pass). An invalid byte in the subject matches only `?`, `*`, a negated
bracket or itself (as a single "character" with cp = byte value ≥ 0x80
outside any valid range, so it cannot be matched by `[à-ÿ]`: use cp =
0x110000 + byte for invalid bytes to keep it out of every real range).

`builtin_wc.c`: `-m` = `mb_len` of the buffer, carried across read chunks
(a character may straddle two reads: keep up to 3 bytes of carry, the
simplest correct form is counting non-continuation bytes for valid
input and falling back to `mb_len` per chunk otherwise; write the
straightforward carry version and test with 1-byte reads).

`builtin_read.c` / `wordlist_cat.c` / `wordlist_glob.c` (IFS, M6): today
IFS is a byte set queried with `str_chr`/`scan_charsetnskip`. With
non-ASCII IFS characters: build once per split a small array of
`(ptr, len)` characters from IFS; a position is a delimiter when
`mb_clen` bytes at that position equal one of them. All-ASCII IFS keeps
the byte set path (the common case, zero cost).

### Tests (`tests/utf8.sh`, written first — M0)

Run with the binary's own `LC_ALL=C.UTF-8` (set inside the script, as a
plain assignment and as a command prefix — the hook risk above) and with
`LC_ALL=C`. One assertion per line, "byte build" expectation in the
comment. Cases (`é` = C3 A9, `€` = E2 82 AC, `😀` = F0 9F 98 80, and
`\351` = a lone byte E9, invalid):
- `x=é; echo ${#x}` → 1 (UTF-8) / 2 (C); `x=€😀; echo ${#x}` → 2 / 7;
  `x=a\351b; echo ${#x}` → 3 / 3 (invalid byte = one character);
  `x=; echo ${#x}` → 0.
- `x=éa; echo ${x#?}` → `a` / `\251a` (C: strips one byte);
  `${x%?}`, `${x##*}`, `${x%%?}`, `${x#é}`, `${x#[é]}`, `${x#[à-ÿ]}`.
- `case é in ?) …` → match / no match; `case é in [é]`, `[a-z]` (no),
  `[à-ÿ]` (yes), `[!a]` (yes), `case €x in ?x)`, `case '*é' in \*?)`.
- `${x:0:1}`, `${x:1}`, `${x: -1}` on `éa€` (only if `WITH_PARAM_RANGE`).
- `set -- a b c; IFS=é; echo "$*"` → `aéb…` (separator = whole char);
  `IFS=€ read a b <<<` … splits at the 3-byte char; IFS=`é` and input
  containing byte A9 alone must not split.
- `echo \é '*é*'`, `echo "é"`, names `é=1` must still be an error
  (identifiers stay ASCII), redirect to a file called `é`.
- `printf '%c' é | od -c` → **one byte C3** in both builds (POSIX);
  `printf '%.1s' é` → C3.
- `wc -m` and `wc -c` on `é€😀` → 3 and 9 (UTF-8) / 9 and 9 (C).
- Line editor (M5): scripted through the pty helper in
  `tests/pty-run` — type `é`, press Backspace, expect an empty line; type
  `aé`, Left, Left, `X` → `Xaé`; a partial sequence written in two writes
  (C3, then A9) must produce one `é`.

### Sites (byte behaviour in the right column must stay exactly as today)

| File:line | Today | UTF-8 change | Est. lines |
|---|---|---|---|
| `expand/expand_param.c:265` `S_STRLEN` | `fmt_ulong(vlen)` | `mb_len(v, vlen)` | 2 |
| `:352` `S_RSSFX` (`%`) | `i` from `vlen-1` down by 1 | `i -= mb_plen(v, i)` | 4 |
| `:370` `S_RLSFX` (`%%`) | `i++` up to `vlen` | `i += mb_clen(v+i, vlen-i)` | 3 |
| `:388` `S_RSPFX` (`#`) | `i++` | same | 3 |
| `:409` `S_RLPFX` (`##`) | `i--` | `i -= mb_plen(v, i)` | 3 |
| `:423` `S_RANGE` (`${v:off:len}`, `WITH_PARAM_RANGE`) | byte offset/length | offsets are characters: `mb_off` twice | 6 |
| `expand_param.c` (`$*`), `wordlist_glob.c` | `"$*"` joins with `ifs[0]` | `mb_clen(ifs, ifslen)` bytes | 4 |
| `lib/path/path_fnmatch.c` | `?`, `*` backtrack, bracket members/ranges by byte | `?` and star step by `mb_clen`; bracket members decoded with `mb_get` (`[éü]`, `[à-ÿ]` by code point); literal runs unchanged (byte compare is correct) | 40-60 |
| `wordlist/wordlist_glob.c` | libc `glob()` | see "libc" below | 5-10 |
| `wordlist_cat.c`, `wordlist_glob.c`, `builtin_read.c` | IFS as a *byte* set (`str_chr`, `scan_charsetnskip`) | only matters when IFS contains non-ASCII: add `mb_span`/`mb_cspan`. **P3**, known gap until done | 30 |
| `builtin_printf.c:308-345` | `%s` width/precision and `%c` in bytes | **none** — POSIX says bytes (see above) | 0 |
| `builtin_wc.c` | `-m` = bytes; `-L` = bytes | `-m`: `mb_len` (one per character; invalid byte = 1); `-L`: `mb_cols` | 20 |
| `builtin_expr.c`, `lib/dfa` | bytes | `length`/`index`; regex via `DFA_UTF8` (section 10) | later |
| `src/term/*` (below) | column = byte index | see below | 100-150 |
| `sh/sh_init.c`, `var/var_setsa.c`, `var/var_unset.c` | — | `mb_locale()` calls | 10 |
| `parse/*`, `source/*` error columns | byte column | cosmetic, **not planned** | 0 |
| `getopts` / `lib/shell/shell_getopt.c` | one byte per option | multibyte option letters: **not planned** | 0 |

**Line editor (F).** `term_pos` is at once the byte index into
`term_cmdline` and the number of columns, and `term_left(n)` emits `n`
backspaces. Least invasive fix: keep `term_pos` a **byte** offset and
make the cursor-motion primitives convert bytes to columns —
`term_left(bytes)`/`term_right(bytes)` compute `mb_cols(slice)` and emit
that many `\b`/`CSI D`. Callers that already work in bytes stay as they
are. Only the "one character" operations change: `term_backspace`
(remove `mb_plen` bytes), `term_delete` (`mb_clen`), the `C`/`D` arrow
handling in `term_ansi.c` (count characters via `mb_off`),
`term_insertc` (takes a whole character: `term_read.c:188-190` must
buffer a partial sequence until complete), and `term_complete.c`
(common-prefix truncation at a character boundary; per-char insertion).
Without this, a UTF-8 build corrupts the command line on the first
backspace over a multibyte character, so **M5 gates enabling `WITH_UTF8`
for interactive use**. There is no prompt-width tracking today, so
nothing to change in `prompt/`.

**libc (C).** Pathname expansion is the platform's `glob()`
(`wordlist_glob.c`; `lib/unix/glob.c` is Windows-only), and glibc/musl
`glob`/`fnmatch` follow the locale set with `setlocale`, which shish
never calls. Options: (a) leave it — `?` in a *pathname* pattern stays
bytewise, everything else is right (documented gap); (b) under
`HAVE_SETLOCALE`, call `setlocale(LC_CTYPE, "")` when `mb_utf8` turns on
so libc agrees (glibc, musl); dietlibc/mingw stay at (a). Start with (a),
add (b) as its own step. The internal `glob` planned in section 15.3
(`USE_LIBC_GLOB=OFF`) removes the problem for static builds without
`setlocale`: it matches with `path_fnmatch`, which M3 makes UTF-8-aware.

### What was found in the existing UTF-8 code (looked at only after the design above)

shish's own `lib/utf8/` was rewritten on 2026-09-27: the unsafe `u8len`/`u8towc`/`wctou8` family is gone and
`u8decode` (strict: no overlong forms, surrogates or values above U+10FFFF; -1 invalid, -2 cut off) and its
siblings are in use (see the status paragraph at the top). That is the decoder `mb_get` would use, so
`scan_utf8` from c-utils is not needed.

`../c-utils/lib` (tried `utf8/`, `ucs/`, `scan/scan_utf8*.c`,
`fmt/fmt_utf8.c`):

| Function | Verdict |
|---|---|
| `scan_utf8(in, len, &cp)` (85 lines) | **use.** Decodes strictly: rejects overlong, stray continuation, truncated, `0xFE`/`0xFF`. Tested 2026-09-19: **accepts** surrogates (`ED A0 80` → U+D800), values above U+10FFFF (`F4 90 80 80`) and 5-byte forms (`F8 88 80 80 80`), so `mb_get` must add `cp <= 0x10FFFF` and a surrogate check (2 lines). Returns 0 on invalid → policy above (one byte, one character). Independent of `wchar_t`. |
| `scan_utf8_sem` | no: also rejects the noncharacters `U+FFFE/FFFF`, `U+FDD0-FDEF`, which are valid scalar values glibc accepts |
| `fmt_utf8(dest, cp)` (35 lines) | keep in reserve for `mb_put` |
| `wc_charwidth(wchar_t)` (61 lines, Kuhn's wcwidth) | **optional**, for `mb_cols`. Linear scan over ~150 range pairs (fine for an editor), Unicode 5-era tables (newer wide emoji are missing), `wchar_t` argument (change to `uint32`). ≈1.5 KB of tables. |
| `u8b_len` | no: counts an invalid byte as **6** (HTML-entity width), shell needs 1 |
| `u8_len` | no: returns 0 for both NUL and invalid, trusts the lead byte |
| `u8b_chrs`, `u8b_rchrs`, `u8*_diff`, `u8s_*` | not needed (search/compare helpers) |
| `wcs_to_u8s`, `u8_to_wc`, … | no: `wchar_t` |
| `ucs/*` (Latin-1 conversion) | not relevant |

Plan (revised after writing the algorithms above): `mb_clen` embeds the
Unicode well-formedness table itself (one `switch`, no surrogate/range
gap to patch), so `scan_utf8.c` is **not needed** for lengths; copy it
only if `mb_get` should reuse its decoder. `fmt_utf8.c` and
`wc_charwidth.c` are copied later, only if `mb_put`/`mb_cols` are built.

### Size estimate (estimates, nothing written)

| Piece | Lines | Code, `WITH_UTF8=1` |
|---|---|---|
| `lib/mb.h` + `lib/mb/` (`mb_locale`, `mb_clen`, `mb_plen`, `mb_len`, `mb_off`, `mb_get`, `mb_cols`) | ≈250 | ≈2-3 KB |
| copied later, optional: `fmt_utf8` 35, width table 61 (`scan_utf8` no longer needed) | ≈100 | ≈0.3 KB + ≈1.5 KB tables |
| call-site edits in A, B, D, E, G | ≈150-200 | ≈1-1.5 KB |
| editor (F) | ≈100-150 | ≈1 KB |
| tests (`tests/utf8.sh`) | ≈200 | — |
| **Total** | **≈500-650 lines** | **≈4-6 KB (+1.5 KB with width tables)** |

**Default build (`WITH_UTF8=0`): 0 bytes** — that is a requirement, not a
hope: compare the stripped `shish` size before/after each milestone
(section 15's tooling) and treat any growth beyond a few bytes of noise as a
bug in the `#else` branch.

### Order of work (each step its own change with test, `fixes/NN` where it fixes something, and this file updated)

- [ ] **M0** — `tests/utf8.sh` with the oracle table (bash's answers; dash
  as the byte reference): it must pass in *both* builds, asserting the
  C-locale answers when `WITH_UTF8=0` **even with `LC_ALL=C.UTF-8`
  exported** (that is the "tiny C-only binary" contract).
- [ ] **M1** — `lib/mb` + `mb_locale()` + hooks (G). `${#x}` alone flips.
- [ ] **M2** — area A: `${#}`, the four removal forms, `${v:off:len}`,
  `"$*"` separator.
- [ ] **M3** — area B: `path_fnmatch` (also fixes `case` and `%`/`#`
  pattern semantics in one place).
- [ ] **M4** — area E: `wc` (`printf` stays bytes), then C(b) `setlocale` if wanted.
- [ ] **M5** — area F: line editor. Gate for interactive `WITH_UTF8`.
- [ ] **M6** — area D (non-ASCII IFS), width table for wide characters.
- [ ] **M7** — section 10's `DFA_UTF8`: character sets as code-point ranges,
  compiled to UTF-8 byte-sequence automata so the DFA stays byte-based
  (the 256-bit bracket sets in section 10 cover the ASCII part only).

### Risks and open questions

- Character classes for non-ASCII stay ASCII-only in the first pass;
  say so in `--help`/docs, or it will be reported as a bug.
- `LC_ALL=C.UTF-8` as a command-prefix assignment: see the hook risk above.
- `${v:off:len}` is a non-POSIX extension already on by default
  (`WITH_PARAM_RANGE`); its UTF-8 behaviour follows bash (characters).
- Invalid input: nothing may crash or loop — fuzz the `mb_*` functions
  with random bytes under ASan+UBSan (memory-safety gate, section 4) before M2 lands.
- `printf` `%c`/`%.Ns` stay bytes (POSIX.1-2024); a later "bash
  compatibility" request to make them characters is a scope change, not a bug.
- `"$*"` with an empty IFS has no separator (`fixes/292`), but `mb_clen(ifs, …)` of an empty IFS would return 1
  for the NUL terminator: keep the `ifs[0] ?` guard.

---

## 27. Variables: scopes, lookup and memory; and what `exec_hash` really costs (plan)

Evidence first (callgrind, MinSizeRel + all builtins, `tests/wordlist/frag.sh`-style script: 400 live variables,
3000 iterations of expansions, assignments, `set --`, `for`, `case`, `$(...)`; and a loop calling a function with a
`local`). Nothing below is implemented.

**What `src/var*` and `src/vartab*` are today** (1526 lines of C in 37 files).
- A scope is `struct vartab`: 64 bucket lists (536 bytes, zeroed by every `vartab_push`: function call, prefix
  assignment, `$(...)`, subshell, pipeline stage, `env`). Pop walks all 64 buckets.
- A lookup (`var_search`) hashes the name twice (`var_rndhash`, a 4-round mixer, picks the bucket and filters;
  `var_lexhash` packs 6 bits per character so lists stay sorted) and then probes the bucket of every scope from the
  innermost to the root. Names up to 10 characters are matched by `lexhash` alone, longer ones by `var_bsearch`.
- A second, global list `var_list` is kept sorted by `lexhash`; a new name is inserted by walking it. `var_export`
  and `var_count` walk it too, and `exec_program` calls both for every external command (two O(n) walks).
- A variable is a 128-byte `struct var` (4 list pointers, 2 hashes, 3 scope pointers, a `call` pointer) plus a separate
  `name=value` buffer from `stralloc` (at least 31 bytes): two mallocs, **208 bytes per variable** measured with
  20000 variables. A shadowing variable borrows its parent's string (`sa.a == 0`) until first written.
- Good and to keep: the `name=value` layout (envp points straight into it), buffer reuse on reassignment, borrowed
  strings for imported environment variables, `V_LOCAL`/`function` scope rules (non-local assignments skip the
  transient function scope; a `V_LOCAL` variable found in any scope is reused).

**Measured costs.**

| | instructions |
| --- | --- |
| `vartab_hash` per lookup | 187 (`rndhash` 122, `lexhash` 41) |
| `var_search` per lookup, all in | about 307 |
| lookups, share of the whole run | 17.5% (about 63 lookups per loop iteration) |
| `var_vdefault` calls | 88000 in 3000 iterations, nearly all `IFS` (one per simple command, `for`, `$*`); 10% of the run |
| `vartab_cleanup` per function call | about 800 (the 64-bucket walk) |
| function call scope, all in (`push` + `create` + `add` + `pop`) | about 17% of a call loop |

**Findings.**
1. Hashing is about 60% of a lookup, and the scope-chain walk is the rest. A plain FNV-1a plus one open-addressing
   probe is about 40 to 60 instructions.
2. `IFS` is looked up through the whole machinery once per command. It only changes when `IFS` is created, assigned,
   unset or its scope pops.
3. The sort order is only observable in `set`, `export -p`, `readonly -p`, and the `local` listing. Keeping two sorted
   structures current on every insert to serve those is the wrong way round: sort the n pointers when printing.
4. The per-scope 64-bucket table is 536 bytes where most scopes hold zero to three variables.
5. `var_unset` leaked the `struct var` (144 bytes per cycle): fixed, `fixes/382`.
6. `exec_hash` pays for `PATH` staleness on every command (below), and `var_create` already calls
   `exec_hash_invalidate_all()` for any `PATH` assignment, so the per-command comparison is only needed for the case
   where a scope pop restores an older `PATH` (`PATH=/x cmd`, `local PATH`); the epoch in step 2 covers that one too.
   `exec_hash` also hashes the name twice (`exec_hash` and `exec_lookup`), and `builtin_search` is a linear scan of
   the table (three passes on a cache miss, once per name).
7. Dead weight: `V_CALL`, the `call` member and `extern var_exported` are gone (checked 2026-12-24); left:
   `var_dump`/`vartab_dump` (only the `dump` builtin), `rndhash`/`lexhash`/`hsearch`/`bsearch` once the table is
   replaced.

**Target design.**
```
global table   open addressing, power-of-two mask, FNV-1a, slot = struct var* (the innermost binding of that name);
               the key is the name inside var->sa.s (borrowed, no copy); grows at 70%
struct var     { sa (name=value), len, offset, flags, parent (the binding it shadows), next (same scope) }  ~72 bytes
struct vartab  { parent, level, function, struct var* vars }                                                 ~32 bytes
push           O(1): link the vartab, nothing zeroed
lookup         one hash, one probe; no walk over scopes, no per-scope table
create         in scope S: new var, parent = slot's old var, slot = new var, link into S->vars
pop            for each var in S->vars: slot = var->parent (or erase); release the node
print          collect pointers, sort by name, print            (set, export -p, readonly -p)
export         iterate the table; count kept in a counter, so exec_program needs no var_count walk
watch bit      V_WATCH on PATH and IFS: any create/set/unset/pop touching one bumps var_epoch (an int)
```
Semantics that must survive (each has a test or needs one first): shadow borrows the parent's string until written;
`READONLY` is inherited by the shadow; `V_LOCAL` reuse across scopes; `unset` removes every level of the name;
`V_INIT`; `RANDOM`; imported environment variables use caller-provided nodes and borrowed strings; the five
longjmp landings that pop scopes (`sh_pop`, `eval_pop`, `eval_jump`, `eval_return`, `eval_exit`, all
`while(varstack != saved) vartab_pop(varstack)`, which still works unchanged); `struct env` snapshots `varstack` for
subshells.

**Arena (what fits and what does not).**
- Values and root-scope nodes: no. They are freed in any order and grow; the criteria of section 13 exclude them.
- Nodes of non-root scopes: yes. Their lifetime is the scope, so a `var_arena` is told at `vartab_push` and rewound
  at `vartab_pop`: function-call, prefix-assignment and subshell scopes cost no malloc and no free. The pop must stay
  in step with the five landing sites above (it already is: they all call `vartab_pop`).
- Strings of scope variables: a prefix assignment (`FOO=bar cmd`) and `local x=1` write once, so an exact-size arena
  string fits; the catch is growth (`s="$s x"` in a function loop would leave a hole per append until the function
  returns). Rule: a scope string lives in the arena only until it is first reassigned to a longer value, then it moves
  to the heap (`V_ARENASTR` bit; the five writers of `var->sa` are `var_setv`, `var_setvsa`, `var_set`, `var_setsa`,
  `var_copys`). Measure before doing this part; it may not pay.
- Root-scope nodes: a same-size free list or slab chunk instead of `alloc()` removes the per-node header and keeps
  the nodes together; decide after the new table is in and `mallinfo` is re-measured.

**Order of work** (each step its own commit; `tests/fixed.sh` 5 known failures, `expand-fields.sh`, ctest, yash suite
and ASan+UBSan as for any expansion change; `size shish` must not grow):
1. DONE 2026-10-07 (`fixes/382`): fix `unset-leaks-the-var-node`; delete `V_CALL`, `call`, `var_exported`.
2. [ ] `var_epoch` and `V_WATCH` for `PATH` and `IFS` on the *current* structure: `wordlist_init` callers read a cached
   `IFS` pointer, `exec_hash` compares an epoch instead of `var_value("PATH")` plus `strcmp` (see below). Expected:
   about 8% of the instructions in the workload above from `IFS`, about 6% from `PATH`.
3. The new table and scope list (replaces `vartab_*`, `var_search`, `var_hsearch`, `var_bsearch`, `var_lexhash`,
   `var_rndhash`; adds the sorted print). Expected: lookups from about 307 to about 60 instructions, `struct var`
   128 to about 72 bytes, `struct vartab` 536 to about 32, `vartab_cleanup` from 800 instructions to a few per
   variable; fewer lines (the two hashes and both searches are about 250 of the 1526).
4. [ ] Scope arena for nodes, then (if measured worth it) for strings.
5. [ ] `exec_program`: drop the `var_count` walk (count kept by step 3).
Measure each step with `tests/wordlist/frag.sh` + `mallinfo.c`, a function-call loop, and callgrind; keep the numbers
in this section.

**`exec_hash` with `lib/hashmap`: WILL NEVER BE IMPLEMENTED UNTIL FURTHER RESEARCHED.**
- Measured (32840 calls): 822 instructions per cached lookup. `var_value("PATH")` is 444 of them and the `strcmp` of
  PATH against the last-seen copy is 199, together 78%; the table itself (`exec_hashstr` twice, `exec_lookup`) is
  about 100. Swapping the table for `lib/hashmap` would therefore change almost nothing; step 2 above is the fix.
- Lines: `exec_hashstr.c`, `exec_lookup.c`, `exec_create.c` are about 60, `builtin_hash.c` and `exec_search.c` walk
  `exec_hashtbl` by hand in five places (`hashmap_next()` would shorten those). But the entry carries `hits`, `mask`,
  `cmd` and its own name, so the map would store a pointer to it: two allocations per command, as today, plus the
  key `strdup` that `hashmap_put2()` makes (and again on every rehash).
- Binary size: the `lib/hashmap` objects are 2958 bytes of text in the default build (a MinSizeRel figure is not
  measured) and are already linked when `awk` is; the shell would gain them only if built without `awk`. The saving
  from deleting `exec_hashstr/lookup/create` (about 60 lines) is far smaller than that, so size does not favour it.
- If it is ever tried, `lib/hashmap` should first learn: borrowed keys (`hashmap_put_borrowed`: no `strdup`, no free),
  `& (capacity - 1)` instead of `% capacity` per probe, a rehash that moves entries instead of re-`put`ting them, and
  an `hashmap_entry` embedded in the caller's struct (intrusive, no `void*` value). The first three also help `awk`.
  Open questions: does the shell link `awk` often enough to count the size as free; is a 32-slot chain really worse
  than open addressing at under 30 entries (probably not).

## In progress: harness mode (design sketch 2026-12-23)

Done: the command resolution hook, `--harness SETUP` and `--control SOCKET` (`doc/ast-harness.md`,
`tests/harness.sh`). Still open:

1. [ ] **JSON builtin**: a small, fault-tolerant NDJSON / JSON5 tokenizer (brackets and braces balanced with a
   bitmap), reading one line or one block, scanning in place, to get the tool calls out of string values.
   Strings are selected by a criterion (value over N bytes, key in a set of names) and set as variables under a
   prefix, the name made from the JSON pointer (`TOOLCALL_...`); untrusted keys: mapping, collisions, never
   exported.
2. [ ] **fd restrictions**: all builtins go through `struct fd`, which can be limited (read only, some
   directories, to some depth); about 20 builtin files call `open`/`unlink`/`mkdir` themselves, and programs
   need `no exec` or an OS sandbox. See `doc/fs-layer-plan.md`. The control channel changes those settings.
3. [ ] **`monitor`** (control prompt only): open streams of the AST, the trace or the output.
4. [ ] Harness mode in the autotools build.

## AST harness follow-ups (`BUILD_AST_HARNESS`, see `doc/ast-harness.md`)

- [ ] Run the definition-of-done form by hand (`printf 'n\n' | shish --ast-harness -c 'echo hello; rm -rf /'`); only the
  uncalled-function variant is in `tests/ast_harness.sh`.
- [ ] More visitors (`$(...)` bodies, `eval`, `dd of=/dev/...`, `mkfs`); a way to load them.
- The transform edits the tree, not the text.

## Interrupt handler for builtins (Ctrl-C, SIGINT emulation)

Model: QuickJS `JS_SetInterruptHandler`; see `doc/interrupt.md`. Done: the handler API, an interactive shell
catches `SIGINT`, builtins and filter chains poll, the evaluator polls before every command and loop
iteration and unwinds to the prompt (native and WASI), a foreground child killed by INT ends the list,
`AbortSignal` in `web/wasi-host.js`, `tests/term-interrupt.sh`. Open:

1. [ ] Poll in the other long loops: `cp`/`mv` copy, `sort`, `xargs`, `find`/`walk`, `read`, `wait`.
2. [ ] A child killed by INT inside a subshell or `$( )` does not end the outer list (`sigint5-p.tst` expects the
   shell to go on).

## Binary AST stream (`BUILD_BINARY_AST`, `"\0AST\4"`)

Done (see `doc/binary-ast.md`, "Stream"): `shparse -T` writes a stream, `shish` runs it a chunk at a time in a reused
arena, `shformat` and `shparse -D` read it, `tests/binary-ast.sh` covers it. Open:

1. [ ] A stream is not written by `shparse -C`: comments are dropped (`shast.js -T` drops those between commands).
