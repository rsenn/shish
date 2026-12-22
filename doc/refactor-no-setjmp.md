# Refactor: evaluate without setjmp/longjmp (task list)

Implementation plan for option C of `doc/proposal-no-setjmp.md`. Read that file first
(sections 2 to 6); this one only says **what to do, in which order, and how to check it**.

Each task is small: one to three files, one idea, one check. Do the tasks **in order**. Do not
merge tasks, do not skip ahead, do not "improve" anything the task does not name.

## Rules for the implementer

1. **One task at a time.** Finish it, run its **Check**, then stop and report: task id, files
   changed, check output. Do not start the next task in the same step.
2. **A task that fails its check is not done.** Fix it or revert it (`git checkout -- <file>`);
   never leave the tree red and move on. If the fix is not obvious after two tries, stop and
   report what you saw.
3. **Behaviour must not change at any task boundary.** The shell works after every task. During
   the migration `longjmp` still carries every jump kind that has not been converted yet.
4. **Library calls** in `src/`: `str_len()` not `strlen()`, `byte_copy()` not `memcpy()` (see
   `CLAUDE.md`). Boolean struct members are one-bit fields. Integer members take the type of the
   value they hold.
5. **Comments** follow `CLAUDE.md`: struct member 1-2 lines, anything else 4 lines max, no
   history ("used to", "fixes/NN", "BUGS"), show an expression instead of describing it.
   When you delete code, delete the comment that explained it. Do not rewrite other comments.
6. **Surgical.** Do not rename, reformat or reorder code you are not changing. Do not touch the
   Emscripten-only `src/sh/shutil_*.c` setjmp sites (`shutil_syntax_error`).
7. **Build** with `. ./cfg.sh; cfg -DCMAKE_BUILD_TYPE=Debug -DENABLE_TRACE=ON` into
   `build/x86_64-linux-gnu` (or another dir if the user says so), then
   `cmake --build build/x86_64-linux-gnu -j`. A task that touches code is checked with a **debug**
   build (so the `EVAL_UNWINDING` assertion from P1.4 is active), unless it says otherwise.
8. **Test commands** used below (run from the build dir):
   - `T1`: `ctest -R 'fixed|unwind|loop|for|function|subshell|return|break|eval|trap' --output-on-failure`
   - `T2`: `ctest -j4 --output-on-failure` (everything, incl. `tests/posix`)
   - Compare against the baseline recorded in P0.2, never against "all green".
9. **Do not commit** unless the user asks. When a phase ends (marked **CHECKPOINT**), add one
   `ChangeLog` entry for the phase (same format as the existing entries) and tell the user the
   phase is ready to commit.
10. If you find a bug that is not part of the task, add it to `BUGS` with a repro command and
    carry on with the task.

## How a missed check looks (read once)

The failure mode of this refactor is a command that **still runs after `exit`/`break`**. Two
defences: the assertion from P1.4 (abort in debug builds) and the tests from P0.3/P0.4. If a test
prints output after an `exit`, a propagation check is missing on the path between the raise and
the target; find it with the `TRACE` modules `eval,exec` (`SHISH_TRACE=eval,exec`, see
`CLAUDE.md`).

How to find every place that needs a check, used in many tasks below:

```sh
grep -n 'eval_tree(\|eval_node(\|eval_node_bgnd(\|eval_command(\|eval_cmdlist(\|eval_simple_command(' src/eval/*.c src/exec/*.c src/builtin/*.c
```

The rule for a propagation check: **directly after a call that may evaluate commands, and before
any further side effect** (next command, errexit test, trap run, variable assignment, redirection,
fd or memory use that assumes the command ran) write

```c
if(EVAL_UNWINDING())
  return ret;     /* or the function's own "nothing" value */
```

before the function's own cleanup it must still do (`eval_pop`, frees). If the function owns
something that must be released, release it first, then return.

---

## Phase 0: baseline and safety net (no source change)

### P0.1 Build the baseline binary

- Do: `. ./cfg.sh; cfg -DCMAKE_BUILD_TYPE=Debug -DENABLE_TRACE=ON`, build. Then
  `cp build/x86_64-linux-gnu/shish $SCRATCH/shish.base` (scratchpad dir, outside the repo).
- Check: `$SCRATCH/shish.base -c 'echo ok'` prints `ok`.

### P0.2 Record the test baseline

- Do: run `T2` on the unmodified tree; save the list of failing tests (names only) to
  `$SCRATCH/baseline-fail.txt`. Also run `tests/fixed.sh` through the built shell and save its
  `FAIL` lines to `$SCRATCH/baseline-fixed.txt` (the proposal says 5 are failing already: bg,
  backquote reprinting, job banner, redirections).
- Check: both files exist. Nothing in the repo changed (`git status`).
- From now on "no regression" means: the failing set is a subset of these two files.

### P0.3 Write `tests/unwind.sh`: break and continue

- Files: new `tests/unwind.sh` (POSIX sh, `#!/bin/sh`, first lines
  `. "$(dirname "$0")/common.sh"`, last line `summary`; every check via `assert_equal`).
  CMake registers new `tests/*.sh` files at configure time: re-run `cfg` once.
- Each case is `assert_equal "<expected>" "$(./shish -c '...' 2>&1)" "<what must hold>"`, using
  the shell under test the way the sibling tests do (copy the invocation idiom from
  `tests/fixed.sh`). Cases (expected output in the right-hand column):

  | script | expected |
  |---|---|
  | `for i in 1 2 3; do echo $i; break; echo no; done` | `1` |
  | `for i in 1 2 3; do [ $i = 2 ] && continue; echo $i; done` | `1` and `3` |
  | `while :; do echo a; break; done; echo b` | `a`, `b` |
  | `for i in 1 2; do for j in 1 2; do echo $i$j; break 2; done; done; echo end` | `11`, `end` |
  | `for i in 1 2; do for j in 1 2; do echo $i$j; continue 2; done; done` | `11`, `21` |
  | `for i in 1 2; do for j in 1; do break 5; done; echo no; done; echo end` | `end` |
  | `f() { break; echo in-f; }; for i in 1 2; do f; echo $i; done` | `in-f`, `1`, `in-f`, `2` (break in a function without a loop is ignored) |
  | `for i in 1 2; do ( break; echo sub ); echo $i; done` | `sub`, `1`, `sub`, `2` |
  | `for i in 1 2; do echo $(break; echo c) x; done` | `c x`, `c x` |
  | `for i in 1 2; do eval 'break'; echo no; done; echo end` | `end` |
  | `echo 'break' > $T; for i in 1 2; do . $T; echo no; done; echo end` (`T=$(mktemp)`) | `end` |
  | `for i in 1 2; do case $i in 1) continue;; esac; echo $i; done` | `2` |
  | `i=0; while [ $i -lt 5 ]; do i=$((i+1)); if [ $i = 3 ]; then break; fi; done; echo $i` | `3` |
  | `for i in 1 2 3; do { echo $i; break; } ; done` | `1` |
  | `for i in 1 2 3; do echo $i | { read x; break; }; echo after; done` | stage 2 runs in-process or forked: copy the output `bash` prints, check against `bash` |

  For the last row and any row where you are unsure: run the same script with `bash` and use
  bash's output, unless the repo's other tests show shish deliberately differs.
- Check: every case passes on the **unmodified** tree (`./shish ../../tests/unwind.sh`). A case
  that fails on the baseline is wrong or is a real bug: if real, put it in `BUGS` and remove it
  from the file; do not "fix" the shell in this task.

### P0.4 Extend `tests/unwind.sh`: return and exit

- Same file, same style, appended before `summary`. Cases:

  | script | expected |
  |---|---|
  | `f() { return 3; echo no; }; f; echo $?` | `3` |
  | `f() { for i in 1 2; do return 4; done; echo no; }; f; echo $?` | `4` |
  | `f() { g; echo no-f; }; g() { return 2; }; f; echo $?` | `no-f`, `0`... use bash output |
  | `f() { ( return 5 ); echo $?; }; f` | `5` |
  | `(exit 3); echo $?` | `3` |
  | `f() { exit 6; echo no; }; (f; echo no2); echo $?` | `6` |
  | `echo $(exit 2; echo no) y` | ` y` per bash |
  | `x=$(f() { exit 7; }; f; echo no); echo "[$x]"` | `[]` |
  | `exit 4; echo no` as `-c` script, check status with `$?` of the outer call | `4` |
  | `trap 'echo bye' EXIT; (exit 1); echo mid` | `mid`, `bye` |
  | `(trap 'echo sub' EXIT; exit 1); echo after` | `sub`, `after` |
  | `eval 'exit 3'; echo no` (status of the outer call) | `3` |
  | `echo 'exit 9' > $T; . $T; echo no` | status 9 |
  | `for i in 1 2; do (exit 2); done; echo $?` | `2` |
  | `set -e; f() { false; echo no; }; f; echo no2` | no output, status 1 |
  | `set -e; ( false; echo no ); echo no2` | no output, status 1 |
  | `set -e; false && true; echo yes` | `yes` |
  | `set -e; if false; then :; fi; echo yes` | `yes` |
  | `: ${x?boom}; echo no` (stderr discarded) | no output, status != 0 |
  | `set -u; echo $nope; echo no` | no output, status != 0 |
  | `echo $((1/0)); echo no` | status != 0, `no` not printed (compare bash) |
  | `readonly r=1; r=2; echo no` (non-interactive) | status != 0, no `no` (compare bash) |
  | `eval 'echo a; ('; echo no` (syntax error in eval) | compare bash |
  | `echo 'echo a; )' > $T; . $T; echo no` | compare bash |
  | `echo a | { exit 3; } ; echo $?` | compare bash |
  | `{ exit 5; } & wait $!; echo $?` | `5` |

  For "status" cases, run the script as `./shish -c '...'` then `echo $?` outside, i.e.
  `out=$(./shish -c '...' 2>/dev/null); st=$?`, and use two asserts (output, status).
- Check: all pass on the unmodified tree, or are moved to `BUGS` as in P0.3. Run
  `dash -n tests/unwind.sh` and `checkbashisms tests/unwind.sh`.

**CHECKPOINT 0.** `tests/unwind.sh` is the regression net for every later phase. Report the
number of cases and which (if any) were dropped into `BUGS`.

---

## Phase 1: pending-jump state and propagation macros (still no behaviour change)

### P1.1 Declare the state

- File: `src/eval.h`.
- Do: after `extern struct eval* eval;` add

  ```c
  enum { J_NONE, J_BREAK, J_CONTINUE, J_RETURN, J_EXIT };

  struct eval_pending {
    int kind;           /* J_NONE when idle */
    int value;          /* exit/return status */
    int levels;         /* break/continue: loops still to leave */
    struct eval* target; /* frame that consumes it */
  };

  extern struct eval_pending eval_pending;
  #define EVAL_UNWINDING() (eval_pending.kind != J_NONE)
  ```

  (member comments one line each, like the existing ones in this header).
- Check: build compiles; `size` unchanged within noise.

### P1.2 Define the state, one function per file

- Files: new `src/eval/eval_pending.c` containing only
  `struct eval_pending eval_pending;`. Add it to the eval source list in the CMake file that lists
  `src/eval/*.c` (find it with `grep -rn eval_jump.c CMakeLists.txt src/CMakeLists.txt cmake/ Makefile.am 2>/dev/null`),
  and in the autotools list too if one exists (same grep).
- Check: build links; `nm shish | grep eval_pending` shows the symbol.

### P1.3 Reset helper

- Files: `src/eval.h` (prototype `void eval_pending_clear(void);`), new
  `src/eval/eval_pending_clear.c` (sets all four members to 0/NULL), add to the source list.
- Check: build.

### P1.4 Debug assertion on entry

- Files: `src/eval/eval_node.c`, `src/eval/eval_tree.c`.
- Do: at the top of `eval_node()` and `eval_tree()`, `#ifdef _DEBUG` / `assert(!EVAL_UNWINDING());`
  / `#endif` (use whatever assertion idiom the neighbouring code uses; `grep -n 'assert' src/eval/eval_pop.c`).
  Add a `TRACE(TRACE_EVAL, "unwinding", trace_int("kind", eval_pending.kind))` only if one line;
  skip it otherwise.
- Check: debug build + `T1` same result as baseline (the state is never set yet, so the assertion
  cannot fire).

### P1.5 Clear the state in a forked child

- File: `src/sh/sh_forked.c`.
- Do: call `eval_pending_clear()` next to where it clears `jump` on the inherited frames.
- Check: build, `T1`.

**CHECKPOINT 1.** Nothing sets `eval_pending`; nothing changed at run time. `T1` equals baseline.

---

## Phase 2: propagation checks in the evaluator (inert until a raise exists)

Pure addition: each check is dead code until Phase 3 sets the state. This phase is large but
mechanical; one file per task.

For every task: find the calls with the `grep` above restricted to that file, add the check per
the rule in "How a missed check looks", build, run `T1`. The result must equal baseline.

### P2.1 `src/eval/eval_cmdlist.c`
Checks after each of the 15 child evaluations. Where the code is in a loop over list members,
`break` out of it instead of `return` if there is cleanup after the loop; otherwise `return`.

### P2.2 `src/eval/eval_and_or.c`
Check after the left operand **before** the `&&`/`||` decision, and after the right operand.

### P2.3 `src/eval/eval_if.c`
Check after the condition (before choosing a branch) and after each branch (4 sites).

### P2.4 `src/eval/eval_case.c`
Check after each evaluated command list. Look at line ~78: the "free first" comment says the
word buffer is freed before the commands run; confirm the check comes after that free, not before
a leak.

### P2.5 `src/eval/eval_time.c`, `src/eval/eval_command.c`, `src/eval/eval_node_bgnd.c`
Check after each child call. In `eval_time.c` the timing report must still be skipped when
unwinding (return before printing).

### P2.6 `src/eval/eval_node.c`
Check after the dispatch to each node kind, before any post-processing.

### P2.7 `src/eval/eval_tree.c`
After `eval_node_bgnd(...)`: `if(EVAL_UNWINDING()) return ret;` **before** the errexit test, before
`trap_run_pending`, before the `E_EXIT` tail `sh_exit`. Read the function top to bottom first and
list in your report the three lines that the check now precedes.

### P2.8 `src/eval/eval_simple_command.c`
Read it in full. Checks go after: each expansion step that calls eval code (command
substitution is evaluated by `expand_command`), after redirection setup, after `exec_command`
returns. Do **not** yet touch the 2 `sh_exit` sites.

### P2.9 `src/exec/exec_command.c`
After the function-body evaluation and after any builtin call that can run commands, check. Keep
`exec_function_leave`, `vartab_pop`, `sh_pop` and `eval_pop` on the path: the check goes **after**
the cleanup of that frame, not before (a function frame must still be popped when a `break`
or `exit` passes through it).

### P2.10 `src/builtin/builtin_eval.c`, `src/builtin/builtin_source.c`, `src/builtin/builtin_trap.c`
Check after each evaluation of a parsed string/file/trap action. The source/eval string must
still be popped (`source_popfd`) on the way out. Do not change the `setjmp` in
`builtin_source.c` yet.

### P2.11 `src/eval/eval_pipeline.c`, `src/eval/eval_subshell.c`, `src/expand/expand_command.c`
Check after the body evaluation, **after** the frame's own cleanup. Do not touch the `setjmp`.

### P2.12 `src/sh/sh_loop.c`
After each top-level `eval_tree`: if `EVAL_UNWINDING()` and `kind == J_EXIT`, take the exit path
`sh_loop` uses for `exit` today (do not invent a new one; read the file); for any other kind call
`eval_pending_clear()` and continue. Inert today.

**CHECKPOINT 2.** `T2` equals baseline. `size shish` before/after: record both numbers in the
phase ChangeLog entry.

---

## Phase 3: break and continue without longjmp

The smallest vertical slice (proposal section 8). `return`/`exit` still use `longjmp`.

### P3.1 Make `eval_jump` raise instead of jump

- File: `src/eval/eval_jump.c`.
- Do: keep the frame walk exactly as it is. Replace the end of the function (the `!j && sf`
  branch and the `if(j)` branch with the unwind block and both `longjmp`s) by
  `eval_pending` assignment and `return`:

  ```c
  eval_pending.kind = cont ? J_CONTINUE : J_BREAK;
  eval_pending.levels = levels_remaining;   /* loops still to leave after the target */
  eval_pending.target = j;                   /* NULL if no loop found: see P3.2 */
  ```

  Use the variables the function already has; do not change how `levels` is counted. If no loop
  is found (`!j`), keep today's behaviour: nothing is raised (the "ignored" cases in the test
  table) **except** the `.` source frame case, handled in P3.2.
- Do not delete the unwind block yet: comment it out is forbidden; delete it, because after this
  task nobody jumps. The loops now do the unwinding by returning (P3.3, P3.4) and **must land in
  the same step**: do P3.1 to P3.5 as one unit, build once at the end, and only then run tests.
- Check: deferred to P3.5.

### P3.2 `.` (source) frame: stop being special

- Files: `src/eval/eval_jump.c`, `src/builtin/builtin_source.c`, `src/eval.h`.
- Do: in the walk, `E_SOURCE` frames are skipped like any transparent frame (like `E_EVAL`
  today: `(e->flags & (E_ROOT | E_EVAL)) == E_ROOT` becomes `... | E_SOURCE`). Delete
  `sf`, the `sf->pending/pendcont` writes, and in `builtin_source.c` the code at ~line 145 that
  re-raises them after popping the frame. Remove `pending` and `pendcont` from `struct eval`.
  `builtin_source.c` keeps its `setjmp` for `return` until Phase 4.
- Check: deferred to P3.5.

### P3.3 `eval_loop` consumes break/continue

- File: `src/eval/eval_loop.c`.
- Do: delete `setjmp(en.jumpbuf)` and the `if(...) { eval = en.parent; return ...}` block (keep
  `en.jump = 1`, the walk needs it). After `eval_tree(e, nloop->test, ...)` and after
  `eval_tree(e, nloop->cmds, ...)` add one shared consume step. Write it once, as a static helper
  in the same file is **not** allowed (one function per file): put it in a new
  `src/eval/eval_consume_loop.c`:

  ```c
  /* 0: not for us, keep unwinding (caller returns); 1: leave this loop; 2: next iteration */
  int eval_consume_loop(struct eval* en);
  ```

  Logic: if not unwinding, return -1 (nothing pending; caller carries on). If `target != en`,
  return 0. If `kind == J_BREAK`/`J_CONTINUE`: `levels--`; if `levels > 0` find the next enclosing
  loop with `jump && (flags & E_LOOP)` walking `en->parent` the same way `eval_jump` walks (stop
  at `E_FUNCTION` or plain `E_ROOT`), set `target` to it and return 1 (leave this loop, still
  unwinding); if `levels == 0`: `arena_rewind(&expand_arena, en->apos); wordlist_pool_release(en->pool);
  eval_pending_clear();` and return 2 for continue, 1 for break. Any other kind (`J_RETURN`,
  `J_EXIT`) returns 0.
  In `eval_loop`: map the result: `0` -> `eval_pop(&en)` then `return` the current status (the
  frame must be popped: the frame is **ours**, the jump is not); `1` -> `break` out of `for(;;)`;
  `2` -> `continue` (re-run the test); `-1` -> proceed as today.
  Keep `sh->exitcode = e->exitcode` semantics of the old landing code: after a break the loop
  returns `e->exitcode` (see the existing comment in the file; keep that one comment).
- Check: deferred to P3.5.

### P3.4 `eval_for` consumes break/continue

- File: `src/eval/eval_for.c`. Same as P3.3, using `eval_consume_loop` (add it to the source
  list in P3.3). Delete `setjmp(en.jumpbuf)`; the old `== 2` (continue) branch becomes result `2`.
  Free the word list on every exit path of the loop (read the function: the word list /
  `wordlist_pool` release that the old landing code did must now be done by the normal path).
- Check: deferred to P3.5.

### P3.5 Build and verify the slice

- Do: build debug. Run `./shish ../../tests/unwind.sh` and `T1`, `T2`.
- Check: all break/continue cases of `tests/unwind.sh` pass; failing set equals baseline.
  Fix by adding the missing check (find it with `SHISH_TRACE=eval,exec`), not by touching
  `eval_jump`. Also run once under valgrind or ASan for a loop+function+eval+`.` script:
  `valgrind -q ./shish -c 'for i in 1 2; do eval break; done; f(){ for j in 1 2; do break; done; }; f'`
  (no errors, no leaks beyond baseline).
- Add to `BUGS`/`fixes/`: nothing (refactor, not a fix). Add one `ChangeLog` entry.

**CHECKPOINT 3.** break/continue never longjmp. `grep -n longjmp src/eval/eval_jump.c` is empty.

---

## Phase 4: return without longjmp

### P4.1 `eval_return` raises

- File: `src/eval/eval_return.c`. Keep the target walk (nearest `E_FUNCTION` or `E_ROOT`
  that has `jump`). Replace the unwind block + `longjmp` with
  `eval_pending.kind = J_RETURN; eval_pending.value = value; eval_pending.target = f;` and
  return. Delete the unwind block and its comments.

### P4.2 Function frame consumes `J_RETURN`

- File: `src/exec/exec_command.c` (the `E_FUNCTION` block, ~line 240).
- Do: delete `setjmp(e.jumpbuf)`. After the function body evaluation: if `EVAL_UNWINDING()` and
  `eval_pending.kind == J_RETURN && eval_pending.target == &e`: `ret = eval_pending.value`,
  `eval_pending_clear()`, rewind arena/pool to `e.apos`/`e.pool`, then fall into the **existing**
  normal post-call code (`exec_function_leave`, `vartab_pop`, `sh_pop`, `eval_pop`). If the
  pending state is for another target, run the same cleanup and `return`. Read the existing
  comment about `f() { (exit 1); }; f` and keep the behaviour: the status the function returns
  is the pending value for `return`, or the body's status otherwise.

### P4.3 Root frames consume `J_RETURN` (subshell, `$( )`, pipeline stage, `.`)

- Files: `src/eval/eval_subshell.c`, `src/expand/expand_command.c`, `src/eval/eval_pipeline.c`,
  `src/builtin/builtin_source.c`. One at a time, in this order. Each still has its `setjmp` for
  `exit`: **do not remove it yet**. Add after the body: if unwinding with `kind == J_RETURN` and
  `target == &en` (for `.`: `&e`): take `value` as the frame's exit code, clear the state, rewind
  arena/pool, continue into the code that the old landing path ran for a `return` (the
  `jmpret & 1` branch). Write the landing code once if it is identical to the `exit` landing: do
  not duplicate; if two copies are unavoidable, say so in the report.

### P4.4 Verify

- Do: build debug, `tests/unwind.sh`, `T1`, `T2`, plus
  `valgrind -q` on the `f() { for i in 1 2; do return 3; done; }; f; ( return 4 ); echo $(return 5)` script.
- Check: equals baseline; `grep -n longjmp src/eval/eval_return.c` empty. ChangeLog entry.

**CHECKPOINT 4.**

---

## Phase 5: exit without longjmp (in-evaluation call sites)

`exit` is the widest producer: 43 call sites in 26 files. Split by *whether the site can run
inside a subshell/function/`$( )`*. A site that always means "the real process ends" keeps
`sh_exit()`.

### P5.1 Classify the call sites (no code change)

- Do: `grep -rn 'sh_exit(' src/ > $SCRATCH/sh_exit-sites.txt`. For every line write one of:
  `RAISE` (can be reached while evaluating: `exit`, `set -e`, `${x?}`, `set -u`, arithmetic
  errors, special-builtin errors, `exec` failure, trap `exit`), `REAL` (end of `main`, usage
  errors before any evaluation, `sh_child` leaving after fork), `HOOK` (`parse_exit_hook`
  assignments, handled in Phase 6). Put the table in `$SCRATCH/sh_exit-classes.txt`. Do not
  edit the source.
- Check: every line of the grep is classified. Show the table to the user in the report and
  **wait for confirmation** of the `REAL`/`RAISE` split before P5.2.

### P5.2 Add `sh_raise_exit`

- Files: `src/sh.h` (prototype `void sh_raise_exit(int code);`), new `src/sh/sh_raise_exit.c`.
- Do: it finds the target like `eval_exit` does today (nearest `E_ROOT` with `jump`, walking
  `eval`), sets `eval_pending = { J_EXIT, code, 0, target }`, runs `target->destructor` (EXIT
  trap) **exactly once**, here, and stores the result in `value`. If there is **no** target
  (outermost shell), it calls today's `sh_exit(code)` and does not return. Reuse the walk by
  moving it from `eval_exit.c` if that is the smaller change; do not copy it.
- Check: build only.

### P5.3 Keep `exit` working for both producers during migration

- Files: `src/eval/eval_exit.c`, `src/sh/sh_exit.c`.
- Do: `sh_exit()` stays as is for now (it still `longjmp`s via `eval_exit`). Nothing changes yet.
  This task only checks that each consumer from P4.3 and the loops understand `J_EXIT` as "not
  mine, propagate" (the helper `eval_consume_loop` already returns 0 for it). Read
  `eval_consume_loop.c` and the three consumers and write in the report: "J_EXIT passes through
  X, Y, Z unchanged".

### P5.4 Consumers handle `J_EXIT`

- Files: `src/eval/eval_subshell.c`, `src/expand/expand_command.c`,
  `src/eval/eval_pipeline.c` (in-process stage), `src/builtin/builtin_source.c`? **No**: `.` is
  not an exit target (`E_ROOT|E_SOURCE`: check the old code; `exit` inside `.` leaves the whole
  subshell). One file per sub-step.
- Do: where the body returns with `kind == J_EXIT && target == &en`: take `value`, clear state,
  rewind arena/pool, go to the old `jmpret & 1` landing code. Keep the `sh_async_exit` re-raise
  after the frame is popped. Do not remove the `setjmp` yet.

### P5.5 Top level consumes `J_EXIT`

- Files: `src/sh/sh_loop.c`, `src/sh/sh_main.c`.
- Do: `sh_loop()` returning with `J_EXIT` pending and `target` the root/NULL: clear the state and
  take today's path for "exit at top level" (`sh_exit(value)` real, with the EXIT trap rules in
  `sh_exit.c`). Also: `sh_forked.c`: the forked child exits with the pending value at its own
  root.
- Check: build, `T1`.

### P5.6 Convert the first raise site: `builtin_exit`

- File: `src/builtin/builtin_exit.c`: `sh_exit(code)` -> `sh_raise_exit(code); return code;`.
- Do: build debug, run `tests/unwind.sh` exit cases and `T1`.
- Check: all exit cases pass. This is the first real test of P5.2 to P5.5: if one fails, find
  the missing consumer/check with `SHISH_TRACE=eval,exec,sh`.

### P5.7 Convert `set -e`

- File: `src/eval/eval_tree.c`: errexit's `sh_exit(ret)` -> `sh_raise_exit(ret)`, then
  `return ret`. The `E_EXIT` tail `ex && sh_exit(ret)` becomes
  `if(ex && !EVAL_UNWINDING()) sh_raise_exit(ret)` as in proposal section 6.
- Check: `tests/unwind.sh` `set -e` cases, `T1`.

### P5.8 Convert special-builtin and exec failures

- Files, **one per sub-step**, each `sh_exit(x)` -> `sh_raise_exit(x)` plus a `return` of the
  builtin's normal status: `builtin_export.c`, `builtin_readonly.c`, `builtin_unset.c`,
  `builtin_exec.c`, `builtin_source.c`, `builtin_trap.c`, `src/exec/exec_command.c` (2 sites),
  `src/exec/exec_program.c`, `src/eval/eval_simple_command.c` (2 sites).
  Exception: a call in a **forked** child right before `_exit`/`exec` stays `sh_exit` (class
  `REAL`).
- Check after each: build, `tests/unwind.sh`, `T1`.

### P5.9 Remove the exit longjmp

- Files: `src/eval/eval_exit.c`, `src/sh/sh_exit.c`.
- Do: once the classification shows no `RAISE` site still calls `sh_exit()`, make `sh_exit()`
  the "real process exit" only (delete the call to `eval_exit`, keep the EXIT-trap and
  `exit()` code), delete `eval_exit.c` and its prototype, and remove the `setjmp`s of
  `eval_subshell.c`, `expand_command.c`, `eval_pipeline.c`, `builtin_source.c`,
  `src/harness/harness_eval.c` (check its `#if` guard first; if it is Emscripten/shutil-only, leave
  it alone and say so) together with their `jmpret` landing code that is now unreachable.
- Check: `grep -rn 'longjmp\|setjmp' src/ | grep -v shutil` shows only comments, which you then
  fix. Build, `tests/unwind.sh`, `T1`, `T2`.

**CHECKPOINT 5.** Equals baseline; one `ChangeLog` entry.

---

## Phase 6: expansion errors

`${x?msg}`, `set -u` and arithmetic errors sit inside functions that return a string, pointer
or `int64`. They now raise and return a "poisoned" value (proposal section 5).

### P6.1 List the expansion entry points (no code change)

- Do: `grep -rn 'expand_[a-z_]*(' src/eval src/exec src/builtin | grep -v '^src/expand'` ->
  `$SCRATCH/expand-entry.txt`; reduce to the distinct functions eval code calls, with the
  caller file:line. Expected 15 to 20: simple command words, assignments, `for`/`case` words,
  redirection words, here-documents.
- Check: list exists; show it in the report.

### P6.2 `sh_exit` in `expand_param.c` (3 sites)

- Do: `sh_exit(code)` -> `sh_raise_exit(code)` and return the function's empty/zero value
  (`NULL`/`0`/empty `stralloc`; use what the neighbouring error path returns, e.g. after
  `${x?}` prints the message). Do this **site by site**; build after each.
- Check: `tests/unwind.sh` cases for `${x?}` and `set -u`.

### P6.3 `sh_exit` in `expand_arith.c`, `expand_arith_unary.c`, `expand_arith_assign.c`

- Same rule; return `0`. In `expand_arith_assign.c` the assignment must **not** be performed
  once raised (test the flag before storing).
- Check: `tests/unwind.sh` arithmetic case.

### P6.4 Check after each expansion entry point

- Files: the callers in `P6.1`, one per sub-step. After the call: `if(EVAL_UNWINDING()) { free what
  this function allocated; return ret; }` **before** the command is run, the next word is
  expanded or an assignment/redirection is applied.
- Check per file: build, `tests/unwind.sh`, `T1`.

### P6.5 Command substitution inside an expansion

- File: `src/expand/expand_command.c`: a `$( )` that raised `J_EXIT`/`J_RETURN` for **its own**
  frame was consumed in P5.4; one that raised `J_BREAK`/`J_CONTINUE` is stopped by the walk at
  `E_ROOT` (unchanged). Only verify with the test table; change code only if a case fails.

**CHECKPOINT 6.** Equals baseline; `grep -rn 'sh_exit(' src/expand` is empty.

---

## Phase 7: parser

Only the in-frame case (`eval`, `.`) matters; a top-level syntax error still ends the shell.

### P7.1 Audit (no code change)

- Do: list `parse_error` call sites and every `parse_exit_hook` use:
  `grep -rn 'parse_error\|parse_exit_hook' src/ | grep -v shutil`. For each parse function in
  `src/parse/` that calls `parse_error`, note what it does afterwards (continues, returns
  `NULL`, assumes it never returns). Output: `$SCRATCH/parse-audit.txt`.
- Check: show a summary (how many functions assume `parse_error` never returns).

### P7.2 `parse_exit_hook` raises instead of jumping

- File: `src/sh/sh_main.c:400` area and `src/parse.h`: the hook assigned to `sh_exit` becomes a
  function that calls `sh_raise_exit(code)` when inside a frame (i.e. a target exists) and
  `sh_exit(code)` otherwise. New file `src/sh/sh_parse_exit.c`. `shutil_exit_hook.c` is left alone.

### P7.3 Parser returns after the hook

- Files: from the audit, one per task, **only** those that assume `parse_error` never returns:
  after the `parse_error(...)` call add `return NULL;` (or the function's failure value) and
  make each caller check for it. Stop and ask if a function has more than 3 callers that would
  need new checks.
- Check: `tests/unwind.sh` syntax-error cases under `eval` and `.`; `T1`; `T2`.

### P7.4 Add the missing check after `parse` in eval/source

- Files: `src/builtin/builtin_eval.c`, `src/builtin/builtin_source.c`, `src/sh/sh_loop.c`:
  after each parse call, `if(EVAL_UNWINDING()) break/return` before evaluating the (partial)
  tree. Free any partial tree first.

**CHECKPOINT 7.**

---

## Phase 8: remove the machinery

### P8.1 Delete the unused members

- File: `src/eval.h`. Remove `jmp_buf jumpbuf;` and `#include <setjmp.h>` from `eval.h` (leave
  `src/sh.h:23` and `shutil.h` if they still need it: `grep -rn setjmp.h src/`).
  `struct eval.source` comment about `exit` inside `eval` longjmping: delete that comment, keep
  the member only if `eval_pop` or the consuming frames still use it (`grep -rn '->source\|\.source' src/eval src/builtin`).
- Check: build with `WARN_WERROR=ON` clean.

### P8.2 Delete dead recovery code

- Files: `src/eval/eval_pop.c` (the `source` recovery block, now dead), `src/eval/eval_jump.c`
  (leftover includes), `src/sh/sh_forked.c` (the comment about jumpbufs: the `jump` clearing
  stays).
- Check: build, `tests/unwind.sh`, `T1`, `T2`; `grep -rn 'jumpbuf' src/ | grep -v shutil` empty.

### P8.3 Measure

- Do: `cfg -DCMAKE_BUILD_TYPE=MinSizeRel` into a second dir, build both the baseline commit
  (`git worktree add -f $SCRATCH/base HEAD~N`, N = number of commits, or ask the user for the
  commit hash) and the current tree, then `size` both. Time
  `for i in $(seq 1 200000); do :; done` and a function-call loop with each binary
  (`time ./shish -c '...'`, 5 runs, median).
- Output: a 4-line table in `doc/refactor-no-setjmp.md` under "Results" (text size, `struct eval`
  `sizeof` via gdb `print sizeof(struct eval)` or `pahole`, loop time, call time).

### P8.4 WebAssembly check

- Do: `. ./cfg.sh; cfg-wasi` (see `cfg-cmake.sh`), then `wasm-objdump -x build/wasi/shish.wasm |
  grep -i 'tag\|exception'` and `wasm-objdump -d ... | grep -c 'throw\|delegate\|try'`.
- Check: expected 0 tags, 0 throws. If any remain, find the source with
  `wasm-objdump -d ... | grep -B30 throw | grep 'func\['` and report; do not guess.
- Run the module under Bun (see `doc/wasm.md` for the web demo's test command) and
  under `wasm3` if installed.

### P8.5 Docs

- Files: `doc/proposal-no-setjmp.md` (set status line to implemented, link here, keep the
  rest), `doc/wasm.md` (remove or adjust the sentences saying EH is required), `TODO.md`
  (remove the item), `ChangeLog` (one final entry).
- Check: `grep -rn 'setjmp' doc/ TODO.md` only mentions history.

**CHECKPOINT 8 / done.** Whole suite equals baseline, `grep -rn 'setjmp\|longjmp' src/` shows
only the `shutil` Emscripten sites, and the wasi module has no EH instructions.

## Progress

Phases 0 to 4 are done: `break`, `continue` and `return` no longer `longjmp`.
Where the code differs from the plan above:

- `struct eval_pending` has no `levels`: `eval_jump()` already walks to the final loop.
- One helper, `eval_loop_next()`; consumers need no arena/pool/fdstack rewind, they return normally.
- A nested `sh_loop()` stops reading on a pending jump instead of clearing it (P2.12).
- `trap_run_pending()` runs no further trap while a jump is pending.
- Missing from the plan: `eval_interrupt_poll()` has its own `setjmp`/`longjmp` (Ctrl-C), and
  `eval_cmdlist()` has two `sh_exit()` sites like `eval_tree()` (add them to P5.7).

Phases 5 to 8 are done, except the measurements of P8.3:

- P7: the parser does not check flags, `parse_gettok()` returns `T_EOF` while `parse_aborted` is set.
- Ctrl-C (not in the plan) is raised as an `exit` that `sh_raise_exit()` aims at `sh_loop()`'s frame.
- `setjmp` remains only in `shutil_*.c` and `harness_eval.c`; the WASI reactor alone gets the EH flags.
- Tests: `tests/unwind.sh`, `tests/nonlocal.sh`.

### P5.1: `sh_exit()` sites

| class | sites |
|---|---|
| RAISE | `builtin_exit`, `builtin_exec`, `builtin_export`, `builtin_readonly`, `builtin_unset`, `builtin_source` (not found), `builtin_trap.c:130`, `eval_tree` (2), `eval_cmdlist` (2), `eval_simple_command`, `exec_command` (2), `expand_param` (3), `expand_arith*` (3), `sh_loop` (syntax error) |
| RAISE, `X_EXEC` only | `exec_program` (2) |
| REAL | `sh_main` (5), `eval_interrupt` (130, not interactive) |
| re-raise for async traps, go with P5.9 | `eval_subshell`, `eval_pipeline`, `expand_command` |

## Results

(filled in by P8.3)
