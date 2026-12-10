# Proposal: evaluate without setjmp/longjmp

Status: **research and design only, nothing is implemented.** The project owner has so far
decided to keep setjmp/longjmp (and with it WebAssembly exception handling); this document
is the cost estimate for the alternative, not a request to start it.

## 1. Why this came up

`build/wasi/shish.wasm` is compiled by wasi-sdk with legacy WebAssembly exception handling
(EH): 1 tag, 1 `throw`, 7 `delegate` in the whole module, and nothing else in the module
uses EH. Those instructions are what `setjmp`/`longjmp` become. Engine support, as found by
the qjs-modules session (`qjs-modules/doc/wasm-runtime-evaluation.md`) and by us:

| Engine | legacy EH (what we emit) | final EH (`try_table`, exnref) | no EH |
|---|---|---|---|
| Bun / JavaScriptCore, Node 23, Chrome | runs (tested: Bun, Node 23) | runs (per docs, untested here) | runs |
| WAMR (qjsm, `WASM_BACKEND=wamr`) | runs (tested 2026-12-10, exception handling on) | rejected | runs |
| wasm3 (qjsm default) | rejected (`unknown memory`) | rejected | runs |
| Wasmer 7.5 | rejected | `--enable-exceptions` | runs |
| Wasmtime | rejected | runs (docs, untested here) | runs |

So the choice is between four things, cheapest first (section 8 recommends an order):

- **A. Keep legacy EH.** Works where it works today (Bun, Node, Chrome, and qjsm with the WAMR backend).
- **B. Emit final EH (exnref)**: a compiler flag, no source change (section 7). Reaches Wasmtime
  and Wasmer, **not** wasm3/WAMR.
- **C. Remove setjmp/longjmp from the evaluator** (this document). Runs everywhere, including
  wasm3 (which rejects legacy EH), and removes EH from every target.
- **D. Run the native binary as a subprocess** (what ollama-repl does for qjsm now).

## 2. Where setjmp/longjmp is used

`grep -rn "setjmp\|longjmp" src/`: 39 lines, 20 files. The mechanism is not only `break` and
`continue`; those are one of five producers.

**Targets (the `setjmp` sites), each with a `struct eval` frame, `en.jump = 1`:**

| Site | Frame flags | Receives |
|---|---|---|
| `src/eval/eval_loop.c:34` (while/until) | `E_LOOP` | break (1), continue (2) |
| `src/eval/eval_for.c:55` (for) | `E_LOOP` | break, continue |
| `src/exec/exec_command.c:240` (function call) | `E_FUNCTION` | `return N` |
| `src/eval/eval_subshell.c:63` (`( ... )`) | `E_ROOT` | `exit`, `return` |
| `src/expand/expand_command.c:93` (`$( ... )`) | `E_ROOT` | `exit`, `return` |
| `src/eval/eval_pipeline.c:468` (non-last stage in-process) | `E_ROOT` | `exit`, `return` |
| `src/builtin/builtin_source.c:119` (`.`) | `E_ROOT\|E_SOURCE` | return, pending break/continue |

(`src/sh/sh_util_wasm.c` has two more for the Emscripten-only `shutil` module; Emscripten
implements setjmp without EH and that target is out of scope.)

**Producers (the `longjmp` sites):**

| Producer | Called from | Target search |
|---|---|---|
| `eval_jump()` (`eval_jump.c:76,110`) | `builtin_break.c` (`break`/`continue`), `builtin_source.c:145` (re-raise after `.`) | nearest `E_LOOP` frames, N levels; stops at `E_FUNCTION`, plain `E_ROOT` |
| `eval_return()` (`eval_return.c:75`) | `builtin_return.c` | nearest `E_FUNCTION` or `E_ROOT` |
| `eval_exit()` (`eval_exit.c:122`) | `sh_exit()`, which has **43 call sites in 26 files** | nearest `E_ROOT`; walks past function frames |
| parse errors | `parse_error()` -> `parse_exit_hook` = `sh_exit` (`sh_main.c:400`) | as `exit` |
| `set -e` | `eval_tree.c` calls `sh_exit(ret)` | as `exit` |

The `sh_exit` call sites matter most: `exit`, `set -e`, `${x?}` and `set -u` errors
(`expand_param.c` 3x, `expand_arith*.c` 3x), special-builtin errors (`export`/`readonly`/`unset`,
`exec`, `.`), a failed `exec`, the tail-command `E_EXIT` path of `eval_tree`, and
`exec_program.c`. Several of them sit deep inside functions that return a string, a pointer
or an `int64`, not a status.

## 3. How it works today

`struct eval` (`src/eval.h`) is a frame chained through `parent`: flags, `exitcode`, the
`fdstack`/`varstack`/`source` levels and the arena/pool marks at push time, a `jmp_buf`, and
`jump` (1 = this frame is a valid target).

A producer **walks the chain** for its target frame, then **unwinds by hand** everything the
`longjmp` is about to skip, and jumps:

```
walk eval chain -> target frame t
fdstack_pop until t->fdstack ; vartab_pop until t->varstack
pop sources until t->source  ; arena_rewind(t->apos) ; wordlist_pool_release(t->pool)
longjmp(t->jumpbuf, code)            code = (value << 1) | 1, or 2 for `continue`
```

The same five unwind lines are copied in `eval_jump.c`, `eval_return.c`, `eval_exit.c`, and
partly `eval_pop.c`. `eval_exit` additionally calls `sh_pop()` for every function frame it
crosses. The comments in these files record the cost: leaked `struct env`/vartab state and
dangling stack-allocated frames each time one cleanup was missed.

What a `longjmp` still skips, because only the shared stacks are unwound: C locals and
heap data of every frame in between (`expand_command.c` holds a `stralloc sa` across the
evaluation; `exec_command.c` function frames hold `exec_function_enter/leave` state).

`sh_forked()` clears `jump` on every inherited frame so a forked child never longjmps into
its parent's frames.

## 4. Proposed design: a pending-jump state, returned up the stack

One idea: a raise does not jump, it **records** and **returns**; every evaluator function
returns immediately while a jump is pending; the target frame consumes it.

```c
enum { J_NONE, J_BREAK, J_CONTINUE, J_RETURN, J_EXIT };

struct eval_pending {         /* global, one jump at a time */
  int kind;                   /* J_NONE when idle */
  int value;                  /* exit/return status */
  int levels;                 /* break/continue: loops still to leave */
  struct eval* target;        /* frame that consumes it */
};
extern struct eval_pending eval_pending;

#define EVAL_UNWINDING() (eval_pending.kind != J_NONE)
```

**Raise.** `eval_jump`, `eval_return` and `eval_exit` keep their existing frame-walk (it
encodes the bash-compatible rules and is already debugged) but end with
`eval_pending = {kind, value, levels, target}; return;` instead of the unwind block and
`longjmp`. `sh_exit()` stays "never returns" for the real process exit (no target frame: it
calls `exit()` as today); a new `sh_raise_exit(code)` is the in-evaluation form used by the
call sites that can run inside a subshell, function or `$( )`.

**Propagate.** After every call that can evaluate commands, and before any further side
effect: `if(EVAL_UNWINDING()) return ret;`.

**Consume.** A target frame checks `eval_pending.target == &en` once its body returns:

```c
/* eval_loop(), after the body or the test: */
if(EVAL_UNWINDING()) {
  if(eval_pending.target != &en)  return ret;      /* not ours: keep unwinding */
  if(eval_pending.kind == J_BREAK && --levels > 0)  ...re-target the next enclosing loop
  eval_pending.kind = J_NONE;                     /* consumed */
  if(kind == J_CONTINUE) continue; else break;
}
```

`eval_function` consumes `J_RETURN`, `eval_subshell`/`expand_command`/pipeline stage consume
`J_EXIT`/`J_RETURN` for their `E_ROOT` frame, `sh_loop()` at top level consumes `J_EXIT`
(terminates the process) and drops a stray `J_BREAK`.

**Cleanup moves to the normal return path.** Each frame already ends with its own
`eval_pop`, `sh_pop`, `vartab_pop`, `fdstack_pop`, `exec_functions_restore` and trap-snapshot
restore: that code now simply runs while the return unwinds. The three hand-written unwind
blocks, `eval_pop`'s source recovery and `eval_jump`'s `sf->pending` re-raise disappear, and
the leak class in the comments above goes with them. The arena/pool rewinds are done by the
consuming frame (`arena_rewind(&expand_arena, en.apos)`).

`struct eval` loses `jumpbuf` (a `jmp_buf` is 200 bytes on x86-64 glibc, so every nested
frame gets smaller), `pending`/`pendcont`; `jump` stays as "valid target".

## 5. Impact on the evaluator

No signature changes: `eval_tree`/`eval_node` keep returning `int`; the status of a jump
travels in `eval_pending`, not in the return value.

| File(s) | Change |
|---|---|
| `eval_tree.c` | after `eval_node_bgnd`: `if(EVAL_UNWINDING()) return ret;` before errexit, `trap_run_pending`, the `E_EXIT` tail `sh_exit`. errexit's `sh_exit(ret)` becomes `sh_raise_exit(ret)` |
| `eval_cmdlist.c` (15 eval calls), `eval_and_or.c`, `eval_if.c` (4), `eval_case.c`, `eval_time.c`, `eval_command.c`, `eval_node.c`, `eval_node_bgnd.c` | one check after each child call (about 35 sites) |
| `eval_loop.c`, `eval_for.c` | consume break/continue; `setjmp` removed; loop condition tests the flag |
| `eval_subshell.c`, `expand_command.c`, `eval_pipeline.c` | consume `J_EXIT`/`J_RETURN`; `setjmp` removed; the `sh_async_exit` re-raise keeps its meaning (`sh_exit` called again after the frame is popped) |
| `exec_command.c` | function frame consumes `J_RETURN`; the special-builtin `sh_exit(ret)` (2 sites) -> raise |
| `builtin_source.c`, `builtin_eval.c` | `.`/`eval` return normally with the pending jump set; `E_SOURCE` is no longer special in the target walk, because `break` can target a loop through the `.` frame directly |
| `builtin_trap.c` (4 eval sites) | check after a trap action; a trap that calls `exit`/`break` raises |
| `sh_loop.c`, `sh_forked.c` | top level consumes `J_EXIT`; a forked child exits with the pending value at its process root |
| `expand_*.c` (7 `sh_exit`) | see below |
| `parse_error.c` | see below |

**Expansion is the hard part.** `${x?msg}`, `set -u` and arithmetic errors call `sh_exit`
inside functions that return values, and the caller then keeps evaluating with whatever came
back. Design: on error the function calls `sh_raise_exit(1)` and returns an empty/zero value
("poisoned"); every expansion *entry point* that eval code calls is followed by one
`EVAL_UNWINDING()` check before the command is executed or the next word expanded; side effects
in expansion (`${x:=v}`, `$((x=...))`, `$( )`) test the flag first. Estimated 15 to 20 entry
points (simple command, assignments, `for`/`case` words, redirections, here-documents).

**Parser.** A syntax error inside `eval 'bad ('` or a sourced file today `longjmp`s out of
the middle of the recursive-descent parser. `parse_error()` already returns `NULL`, so the
parser can unwind by returning `NULL` once it checks it; the audit covers `src/parse/` (47 files).
At top level a non-interactive shell exits as before (`exit(1)`), so only the in-frame case
(`eval`, `.`) needs this.

**Debug assertion.** `eval_node()` and `eval_tree()` assert `!EVAL_UNWINDING()` on entry in
debug builds (and `TRACE` it): a missed check then shows up as an abort in the test suite
instead of a command that silently runs after `exit`.

## 6. Edge cases the design must keep

| Case | Rule to keep | Note |
|---|---|---|
| `break`/`continue` in a function with no loop of its own | reported and ignored, does not reach the caller's loop | the existing walk stops at `E_FUNCTION`; unchanged |
| `break` in `( ... )` or `$( ... )` | same: stops at the `E_ROOT` boundary | unchanged |
| `break 3` with 2 loops | targets the outermost reachable loop | the level counter lives in `eval_pending.levels` |
| `break` in a `.`-sourced file inside a loop | breaks the caller's loop | now falls out of propagation; `E_SOURCE`'s `pending/pendcont` are deleted |
| `eval 'break'`, `eval 'exit 3'` | passes through `eval`; the `eval` string's source is popped on return | `eval_pop`'s source-recovery hack becomes dead |
| `return` in a subshell / `$( )` | ends that subshell with the value, not the enclosing function | target search unchanged |
| `exit` in a function inside `( )` | ends the subshell; function frames are popped on the way | `sh_pop` per function frame is done by the normal return |
| EXIT trap | runs once, in the frame that consumes `J_EXIT`, via `en.destructor` | order must stay: destructor, then pops |
| `exit` inside a trap action or `trap_run_pending` | raised while a trap is running; `trap_exit_running()` path stays a real `exit()` | |
| `set -e` in an `&&`-list, `if` test, `!` | exemptions come from `errexit_suppress`, not from jumps | unchanged |
| tail `E_EXIT` (exec instead of fork) | `ex && sh_exit(ret)` becomes `sh_raise_exit(ret)` only when not already unwinding | |
| forked pipeline stage / background job | a raise inside a forked child ends at the child's own root; `sh_forked()` keeps clearing `jump` on inherited frames, and the pending state is reset in the child | |
| `exec` failing, special-builtin error in non-interactive shell | `sh_exit` -> raise | |
| async `sh_async_exit` (signal trap) | the existing "re-raise after popping the frame" in `eval_subshell`/pipeline/`$( )` stays | |
| a jump raised while another is pending | cannot happen: the assertion above | |

## 7. Alternative B: a final-EH (exnref) build, no rewrite

The legacy opcodes come from the compiler's default EH lowering for setjmp/longjmp. clang can
emit the final proposal instead (LLVM option `-mllvm -wasm-use-legacy-eh=false`, together with
`-mllvm -wasm-enable-sjlj`/`-mexception-handling` as wasi-sdk sets them); the installed
Binaryen v108 has no `--translate-to-exnref`, so converting an existing binary needs a newer
Binaryen. **Not tried here.** The current wasi-sdk build emits the legacy form (checked with
wasm-objdump). This reaches
Wasmtime and Wasmer (`--enable-exceptions`), but **not** wasm3 or WAMR, so it does not
replace C if those engines are required.

## 8. Complexity and recommendation

Estimates are from the call-site counts above, not from a prototype.

| Part | Files | Lines changed (approx) |
|---|---|---|
| pending state + 3 raise functions | `eval.h`, `eval_jump.c`, `eval_return.c`, `eval_exit.c`, `sh_exit.c` | +60, -230 (mostly comments and the duplicated unwind blocks) |
| propagation checks in `eval/` | 13 | +45 |
| consuming frames (loop, for, function, subshell, `$( )`, pipeline, source, sh_loop) | 8 | +90, -40 |
| `sh_exit` -> raise at the in-evaluation call sites | ~15 | +30 |
| expansion entry points + poisoned returns | `expand/`, redirection and assignment paths | +60 |
| parser `NULL` propagation | `parse/` (audit first) | +40 to +100 |
| tests | `tests/fixed.sh`, new `tests/unwind.sh` | +150 |

About 30 to 35 source files and roughly 350 to 450 added or changed lines against about 300
deleted. Medium risk, since the failure mode of a missed check is a command that still runs
after an `exit`; the debug assertion and the existing suites (`tests/*.sh`, `tests/posix`,
`tests/yash`, the many `fixed.sh` cases that exercise exactly these paths) are the net.
`tests/fixed.sh` has 5 failing checks today that are unrelated (bg, backquote reprinting, job
banner, redirections); record that baseline before starting so they are not mistaken for
regressions.

Design metrics (see `CLAUDE.md`):

1. **Binary size**: about 35 compare-and-return pairs add, the three unwind blocks and
   `jmp_buf` handling go; expected net within a couple of KB. Measure `size` on `MinSizeRel`
   before and after.
2. **Lines/complexity**: fewer lines, one cleanup path instead of four; a class of historical
   leaks disappears.
3. **Fragmentation**: unchanged. `struct eval` shrinks by the `jmp_buf`.
4. **Execution time**: one load and branch per node; no `setjmp` cost per loop iteration or
   function call, which is a small gain on the hot path.

**Suggested order**, cheapest first, stopping when the needed engines are covered:

1. Check whether the exnref build (section 7) is enough for the engines that matter. A day or less.
2. If wasm3 in-process (the qjsm default backend) is a real requirement, do C. WAMR already runs
   the legacy-EH build, so qjsm users can pick `WASM_BACKEND=wamr` instead. Prototype `break`/`continue` in
   `eval_loop`/`eval_for` first (the smallest vertical slice: raise, two consumers,
   about 15 check sites), run the suites, then add `return`, then `exit`, then expansion and
   the parser, each behind the same tests.
3. Otherwise keep D (native subprocess) and A.
