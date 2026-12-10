# Running shish-web.wasm in qjsm: wasm3 and WAMR

Status 2026-12-10. Everything here was run on x86_64 Linux unless it says "not tested".
Related: `doc/wasm.md` (building the module), `doc/proposal-no-setjmp.md` (engine table, options to
remove EH), `qjs-modules/doc/wasm-runtime-evaluation.md` (Wasmer, Wasmtime).

## Result

| qjsm build | `build/wasi-tty/shish-web.wasm` |
| --- | --- |
| `WASM_BACKEND=wamr` | compiles, instantiates, runs |
| `WASM_BACKEND=wasm3` (the default) | compiles, instantiates, `_start` fails with `unknown memory` |

## The module

- 1.1 MB, 32 imports, exports `memory` and `_start` only (a WASI command).
- Imports: `wasi_snapshot_preview1` (29 functions) and `wasi_tty` (`interrupted`, `tcgetattr`,
  `tcsetattr`, see `web/wasi-host.js` for the reference implementation).
- Uses **legacy exception handling**: 1 Tag section entry, 1 `throw`, `try`/`catch`/`delegate`
  (33 EH instructions in all, `wasm-objdump -d`). These come from wasi-sdk's setjmp/longjmp lowering.
- One memory, `memory.copy 0 0` and `memory.fill 0` only: no multi-memory.

## WAMR

- Needs `WAMR_BUILD_EXCE_HANDLING=1`. Without it the loader stops at the Tag section with
  `invalid section id`. qjs-modules now sets it unconditionally in `cmake/wamr/CMakeLists.txt`.
- Exception handling works only in the classic interpreter. WAMR's `unsupported_combination.cmake`
  rejects it together with FAST_INTERP, AOT, fast JIT and LLVM JIT. The qjs-modules build uses
  the classic interpreter (no AOT, no JIT, no WASI libc).
- Select it with `cmake -B build/wamr -S . -DWASM_BACKEND=wamr` (qjs-modules).
- Limits of the qjs-modules WAMR backend (`src/wamr-backend.c`), all rejected with
  `wamr backend: ...`:
  - standalone `WebAssembly.Memory`, `Table`, `Global` objects
  - importing a table, memory or global
  - functions with more than one result

  shish-web.wasm needs none of these (it exports its memory and imports only functions). A module
  built the Emscripten way, with a `Memory` created by the host and passed in, does not run.
- Cost: `wasm.so` 579 KB against 444 KB for wasm3, `qjsm` 3.28 MB against 3.19 MB.
- The 290-test `ctest` run has the same 24 failures on both backends (mostly `test-terminal-*` and
  their node/bun/deno variants). The suite does not exercise the WAMR limits above.

## wasm3

- Vendored copy (`third_party/wasm3`, 0.9.2) has `d_m3HasExceptionHandling` on by default
  (`source/m3_config.h`), no build flag needed. Its header comment says legacy `try`/`catch` is
  supported and the `try_table`/`exnref` spellings are not.
- Still fails on shish-web.wasm: `unknown memory` is `m3Err_unknownMemory`, thrown from the
  compiler (`m3_compile.c`) when a memory index is >= the module's memory count, or from
  `EmitSetMemory` when multi-memory is compiled out. The module has one memory and only index 0,
  so the cause is **not found**. Open: bisect which function and opcode raises it.
- `docs/Cookbook.md` there says setjmp/longjmp is "not available". That sits in a toolchain-flags
  section and may be stale.

## What was tested under WAMR

Host: `qjs-modules/lib/wasi.js` (`WASI` class) with a stub `wasi_tty` that returns ENOTTY (25),
the preopen `/` mapped to the current directory. Limits: `systemd-run --user --scope -p MemoryMax=4G`
and `timeout 60`.

```js
import { readFileSync } from 'fs';
import process from 'process';
import { WASI } from '/home/roman/Sources/quickjs/qjs-modules/lib/wasi.js';
if(!globalThis.WebAssembly) await import('/home/roman/Sources/quickjs/qjs-modules/lib/webassembly.js');

const wasi = new WASI({ version: 'preview1', args: ['shish', '-c', process.argv[2]],
                        env: { PATH: '/bin', HOME: '/', PWD: '/' }, preopens: { '/': '.' } });
const imports = wasi.getImportObject();
imports.wasi_tty = { interrupted: () => 0, tcgetattr: () => 25, tcsetattr: () => 25 };
const { instance } = await WebAssembly.instantiate(readFileSync('build/wasi-tty/shish-web.wasm'), imports);
console.log('exit', wasi.start(instance));
```

| Command (`-c`) | Result under WAMR |
| --- | --- |
| `echo hi; echo $((1+2))` | `hi`, `3`, exit 0 |
| `echo hi; (echo sub); echo a \| cat` | `hi`, `sub`, `a`, exit 0 (subshell, pipeline) |
| `f(){ return 3; }; f; echo $?; for i in 1 2 3; do [ $i = 2 ] && break; echo $i; done` | `3`, `1`, exit 0 (return, break) |
| `ls / \| head -3` | lists the preopened directory, exit 0 |

Listing the imports and exports through `WebAssembly.Module.imports()`/`exports()` gives the same
32 and 2 on both backends.

## Telling which engine a qjsm uses

```js
import * as wasm from 'wasm';
wasm.backend         // "wasm3" or "wamr"
wasm.backendVersion  // "0.9.2+28ecb9af6d20" (wasm3), "2.4.3+f5f57c09aee6" (wamr)
```

Without running JS: `grep WASM_BACKEND build/<target>/CMakeCache.txt`, or
`strings wasm.so | grep 'wamr backend'` (WAMR only).

## Not done

- The wasm3 `unknown memory` bisect (above).
- Interactive use: a real `wasi_tty` host (`tcgetattr`/`tcsetattr` on a pty), job control, signals.
  Only the ENOTTY stub was used.
- The `try_table`/`exnref` build (`-mllvm -wasm-use-legacy-eh=false`, section 7 of
  `proposal-no-setjmp.md`) on WAMR and wasm3. Neither is expected to run it.
- WAMR on targets other than x86_64 Linux (aarch64, MinGW, musl, cosmo, Termux). The platform and
  target are now derived from the toolchain, but only the native build was run.
- Making WAMR the qjsm default: blocked by the limits listed above.
