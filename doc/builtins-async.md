# Suspending unmodified builtins: variants

Status: **plan, nothing implemented.** Requirement: `TODO.md`, "Builtin scheduling through the buffer op".

## 1. The problem

A builtin must stop inside its buffer op (`fd_out->w.op` full, `fd_in->r.op` empty, Ctrl-Z) and continue
later, **with its source unchanged**. Its C stack has to survive while other code runs.

```
task A: eval -> builtin_set  -> buffer op  -+
                                            | switch
task B: eval -> builtin_read -> buffer op  <+
```

## 2. Common part: three calls

The buffer ops and the scheduler use only this. Each variant implements it.

| Call | Does |
|---|---|
| `task_new(fn, arg, stacksize)` | prepare a task, do not run it |
| `task_switch(to)` | suspend the caller, continue `to` |
| `task_free(t)` | release a finished or killed task |

Needed by every variant, because the builtins stay unchanged:

- **Shared globals** are swapped on each switch or two stages corrupt each other: `shell_opt`
  (`shell_optind`, `shell_optarg`), `errno`, `fd_in`/`fd_out`, the variable and cwd scopes.
- **Static state in builtins** (13 files under `src/builtin/`, e.g. `find`, `ls`, `printf`, `test`, `awk`):
  the same builtin twice in one chain (`find a | find b`) is not safe. Save it, or decline to chain.
- **A killed task** is never resumed, so what it allocated or opened must be reachable from the task
  and freed there.
- **Stack size** is fixed per task. shish uses `alloca()`; wasm has no guard page, so an overflow is silent.
- **Blocking input**: a task must not block the process in `read(2)` while another one can run.

## 3. Variants

### 3.1 Native: own stacks (baseline, not wasm)

`ucontext`, Windows fibers, or a hand-written switch of about 20 lines per architecture.
musl has no `makecontext()`/`swapcontext()`, and shish targets musl and dietlibc, so plan for the
hand-written switch (x86_64, i386, aarch64) with `ucontext` as the fallback. Stacks come from `mmap` with a
guard page. Size cost: small, not measured. No cost outside a switch.

### 3.2 Asyncify (any wasm engine)

Binaryen rewrites the module (`wasm-opt --asyncify`): every function that can be on the stack at a switch
saves its locals to a buffer and returns (unwind), and later re-enters and skips to the call site (rewind).

Plan, for the WASI builds with our own host:

1. A task is an asyncify buffer plus a region for the C stack.
2. `task_switch()` unwinds into a small trampoline, sets `__stack_pointer` to the target's region and
   rewinds the target. The pass moves neither the pointer nor that memory.
3. The trampoline stays uninstrumented. Driving asyncify from inside the module (imports from module
   `asyncify`) is expected to work, **not tried**; otherwise the loop lives in `web/wasi-host.js`.
4. A CMake option runs the pass after linking.

- Works everywhere, including wasmtime and wasmer.
- Costs size and speed for every script, also those that never switch (section 4).
- Buffer ops and builtins are called through pointers, so `ignore-indirect` cannot be used. An
  "only these" list saves little and a missing entry breaks at run time.
- The `wasix` build already runs this pass, for `fork()`.

### 3.3 Emscripten fibers

`emscripten/fiber.h` is asyncify plus the trampoline and the C-stack switching, ready made:

```c
emscripten_fiber_init_from_current_context(&main, astack, sizeof astack);
emscripten_fiber_init(&t, entry, arg, cstack, sizeof cstack, astack2, sizeof astack2);
emscripten_fiber_swap(&main, &t);
```

Plan: implement section 2 with these calls (about 40 lines), link with `-sASYNCIFY`.

- Least code of the wasm variants. A two-fiber test ran under Node 23.11.1, each keeping its own stack.
- `entry` must never return (the program would end): switch away for the last time instead.
- Same pass as 3.2, so the same size and speed cost.
- **Emscripten only.** The web demo is built with wasi-sdk and our own host; the Emscripten route was
  dropped there (`doc/wasm.md`, decision 1). This would serve only the `-c` playground.

### 3.4 JSPI (JavaScript Promise Integration)

The engine suspends the wasm stack. The host wraps an import with `WebAssembly.Suspending` and an export with
`WebAssembly.promising`; a call to the import then suspends everything down to that export. No rewrite.

Plan, in `web/wasi-host.js`:

1. `task_new()` calls a host import which calls the promising export `task_entry(t)`; it returns to the
   caller as soon as the task first suspends.
2. `task_switch(to)` is a suspending import: resolve `to`'s promise, return a new one for the caller.
3. **The C stack in linear memory is ours to manage.** JSPI does not switch it: give each task a region
   and save and restore `__stack_pointer` around every switch.
4. `fd_read` on a terminal becomes a suspending import too, so a waiting task does not block the others.
5. Without `WebAssembly.Suspending`, keep the buffered pipelines of today.

Point 3, tested with `emcc -sJSPI` under Node 23.11.1: two suspended tasks each held a 64-byte local; after
the first returned and another function ran, the second read the other function's bytes
(`task 1 local Z (expected B)`). In the simple order the test passes, so it is easy to miss.

- No size cost, no speed cost between switches.
- Needs a JavaScript host: no wasmtime or wasmer.
- Only wasm frames may sit between the promising export and the suspending import.
- Each switch goes through the event loop (V8 measured about 1 µs per suspending call).

### 3.5 longjmp

`longjmp()` only discards frames: it jumps down into a frame that is still live.

```
A: setjmp, builtin_set, op: longjmp to scheduler   A's frames are now free space
B: runs on the same stack                          and overwrites them
A: cannot be resumed
```

| Use | Verdict |
|---|---|
| resume a suspended builtin on one stack | impossible |
| copy the stack out, run the other, copy it back | native only, fragile (ASan, `_FORTIFY_SOURCE`); wasm keeps locals and return addresses outside linear memory |
| longjmp between separate stacks | native only, a non-portable way to write 3.1 |
| abort a builtin (kill, Ctrl-C) | works, but skips its cleanup; shish has just removed its longjmps |

In wasm, `longjmp` is implemented with exceptions (or asyncify itself), which also only unwind.

One case needs no second stack at all: the op **calls** the neighbour on top of the current stack. That
works if the neighbour can return when it needs more (a filter `step()`), not for two unmodified builtins.

## 4. Comparison

Measured 2026-12-22 on the existing builds with emsdk's `wasm-opt` 132, `-Oz` with and without
`--asyncify`, no lists. Bytes, gzip in parentheses.

| Module | Plain | Asyncify |
|---|---|---|
| `wasi/shish.wasm` | 482225 (214114) | 840436 (302690): +74% (+41%) |
| `wasi-tty/shish-web.wasm` | 492984 (217748) | 855815 (307427): +74% (+41%) |
| `emscripten-all/shish.wasm` | 477386 (219617) | 837432 (309837): +75% (+41%) |

Speed, 200000 calls of a shell function in a `while` loop, `wasi/shish.wasm` under Node 23.11.1, three runs,
no switch taking place: 0.66-0.69 s plain, 1.01-1.06 s asyncified (about +50%), 10 MB more memory.

| | Native | Asyncify | Fibers | JSPI |
|---|---|---|---|---|
| Builtins unchanged | yes | yes | yes | yes |
| Targets | native | every wasm engine | Emscripten | JS hosts with JSPI |
| Module size | n/a | +74% | +75% | 0 |
| Speed without switches | 0 | about -35% throughput | as asyncify | 0 |
| C stack per task | ours | ours | the API | ours |
| New code (estimate) | 150 lines + asm | 150 lines | 40 lines | 80 C + 60 JS |

Engine support for JSPI: Chrome and Edge 137; Firefox 153 and Safari 27 according to the
[web-features explorer](https://web-platform-dx.github.io/web-features-explorer/features/wasm-jspi/)
(not checked against vendor notes). Node 23.11.1 needs `--experimental-wasm-jspi`. Bun and Deno: unknown.

## 5. Recommendation

1. **Native first** (3.1): defines the three calls, the global swapping and the tests, with real debuggers.
2. **JSPI for the browser** (3.4): the only wasm variant that costs nothing in size, the first design metric.
3. **wasmtime, wasmer and older browsers** keep buffered pipelines. Add asyncify (3.2) only if one of them
   must stream, as an off-by-default build flavour.
4. **Skip Emscripten fibers**: same cost as asyncify on fewer targets.

## 6. Proof-of-concept steps

1. The three calls, natively: `set | { read a; }` without a fork (count with `strace`).
2. Two tasks in one chain for every file with static state: decide swap or decline.
3. Measure the deepest C stack of a task to set `stacksize`.
4. JSPI in `wasi-host.js` under Bun or Node, with the out-of-order stack test above.

## Sources

- [Emscripten: Asyncify](https://emscripten.org/docs/porting/asyncify.html)
- [Emscripten: fiber.h](https://emscripten.org/docs/api_reference/fiber.h.html)
- [V8: JSPI](https://v8.dev/blog/jspi)
- [JSPI proposal overview](https://github.com/WebAssembly/js-promise-integration/blob/main/proposals/js-promise-integration/Overview.md)
