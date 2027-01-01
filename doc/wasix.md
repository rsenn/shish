# shish on WASIX

Status 2027-01-01: the WASIX build works under `wasmer`. The wasm3 and WAMR part is a plan, not started.

## What WASIX is

[WASIX](https://wasix.org) is WASI preview 1 plus the POSIX parts WASI lacks: `fork`, `exec`, pipes,
signals, threads, sockets and a terminal. It is Wasmer's extension, not a W3C or Bytecode Alliance
standard. Its calls are imported from the module `wasix_32v1`, next to `wasi_snapshot_preview1`.

| Runtime | WASIX |
| --- | --- |
| Wasmer | yes |
| WAMR | no: loads `shish.wasm`, the `wasix_32v1` imports stay unlinked |
| wasm3 | no: no `wasix_32v1`, and no SIMD |
| Wasmtime, WasmEdge | no, per the [WASIX docs](https://www.wasix.org/docs/) (not tested here) |

## Building and running under wasmer

```sh
~/.cargo/bin/wasixccenv install-executables ~/.local/bin    # once: wasixcc, wasix++, wasixar, ... on PATH
export WASIXCC_WASM_EXCEPTIONS=no                           # fork() exists only in this sysroot; also for --build
. ./cfg-cmake.sh
cfg-wasix                                                   # build/wasix/, all builtins
cmake --build build/wasix -j
wasmer run build/wasix/shish.wasm -- -c 'echo hi | cat; (echo sub) & wait'
```

- `WASIXCC_WASM_EXCEPTIONS=no` makes `wasixcc` run `wasm-opt --asyncify`, which implements `fork` and
  `setjmp`, and drops the `exnref` requirement. It has to be set for `cmake --build` too, not only for configure.
- `cmake/toolchain-wasix.cmake` sets `WASIX` (the system name stays `Linux`). `WASIX` makes the bundled zlib
  build static-only, gives libarchive its own configure branch (`-sRUN_WASM_OPT=no`, because the link-only
  probes declare a made-up prototype and `wasm-opt --asyncify` rejects that module) and force-includes
  `src/wasix/wasix_compat.h` (`setpriority`, `fchdir`, `mknod`; `utmp.h` for `uptime`) that wasix-libc lacks.
- `compress`, `uncompress` and `digest` stay `AUTO` (off) under `-DBUILTINS=all`; `cfg-wasix`
  turns them on with `-DBUILTIN_COMPRESS=ON -DBUILTIN_UNCOMPRESS=ON -DBUILTIN_DIGEST=ON` (`gzip`, `xz`,
  `md5sum`, ... are their command names).
- Run through `wasmer` 7.5.0: pipelines, subshells, `&`/`wait` (child pid 2), `sha256sum`, `xz` and `gzip`
  round trips work. The `build/wasi` binary does not run there (see BUGS). The interactive prompt is untried.

## The Wasmer package

```sh
scripts/wasmer-package.sh [-p] [-v VERSION] NAMESPACE      # stages build/wasix/wasmer-pkg/, builds shish.webc
wasmer login                                               # once; -p runs `wasmer publish`
wasmer run NAMESPACE/shish -- -c 'echo hi'
```

- The version is `PACKAGE_VERSION` plus `.0`, or `-v`. A published version cannot be changed: a fix to the
  package text is a new version (0.10.0 to 0.10.2 so far).
- The registry resolves the README's relative links against its own site, where they are dead, so the script
  rewrites `doc/NAME.md` to the landing page's `docs/NAME.html` and any other relative link to the file on
  GitHub. The manifest's `homepage` is the landing page.
- The package page's "Executables" tab lists native executables Wasmer compiled from the module; the `.wasm`
  is in the package: `wasmer package download NAMESPACE/shish -o shish.webc`, then `wasmer package unpack
  shish.webc --out-dir out`.
- webassembly.sh cannot run it: that page pulls from wapm.io and runs plain WASI with an old Wasmer-JS.

## Two sysroots

`wasixcc` has one sysroot with wasm exception handling and one without. Only the second declares `fork()`.

| `WASIXCC_WASM_EXCEPTIONS` | Sysroot | `fork` |
| --- | --- | --- |
| unset | `sysroot-exnref-eh` | not declared |
| `no` | `sysroot` | `wasm-opt --asyncify` |

`cmake/wasixcc-nopic` defaults it to `no`, so a plain `make` works. A build directory made with the
other sysroot needs its objects and bundled dependencies deleted.

Other build facts:

- CMake 4 needs `CMAKE_POLICY_VERSION_MINIMUM=3.5` for the bundled `lzo2` and `libarchive`.
- wasm does not link a three-argument `main`.

## What shish.wasm asks of its host

Read from `build/wasix/shish.wasm` (MinSizeRel, all builtins, 1.8 MB).

- Memory: imported `env.memory`, shared, 131 pages initially, 65536 maximum.
- Features: atomics, SIMD (2149 `v128` instructions), relaxed SIMD, bulk memory, sign extension,
  multivalue, reference types, extended const. No exception instructions are needed.
- Exports used by the host: `_start`, `__wasm_signal`, `wasi_thread_start`, `asyncify_*`.
- `wasi.thread-spawn`, 26 functions of `wasi_snapshot_preview1`, and 30 of `wasix_32v1`:

| Group | `wasix_32v1` functions |
| --- | --- |
| process | `proc_fork` `proc_exec4` `proc_join` `proc_exit2` `proc_id` `proc_parent` `proc_signal` |
| signals | `callback_signal` `proc_signals_get` `proc_signals_sizes_get` |
| files | `fd_pipe` `fd_dup` `fd_dup2` `fd_fdflags_get` `fd_fdflags_set` `path_open2` `getcwd` `chdir` |
| terminal | `tty_get` `tty_set` |
| threads | `thread_id` `thread_parallelism` `thread_signal` `thread_exit` `futex_wait` `futex_wake` `futex_wake_all` |
| sockets | `sock_open` `sock_connect` `sock_send_to` |

## Measured in the other engines

Vendored copies in `qjs-modules/third_party/`, x86_64 Linux.

**WAMR** (`iwasm`, built with `WAMR_BUILD_SHARED_MEMORY=1`, `WAMR_BUILD_LIB_WASI_THREADS=1`,
`WAMR_BUILD_SIMD=1`):

- The module loads and starts, imported shared memory included.
- The first call to a missing import ends the run: `proc_signals_sizes_get`.
- Linear memory is mapped `MAP_PRIVATE`, so a host `fork()` copies it.

**wasm3** (28ecb9a, default configuration):

- Parses and loads the module. Compiling every function fails for 212 of 2083.
- Cause: SIMD. `archive_entry_set_rdev` fails on `v128.const`/`v128.store`.
- The non-EH `libc.a` has no `v128` instruction, and a hello world built with
  `-mno-simd128 -mno-relaxed-simd` compiles completely. A shish built that way is not tested.

## Plan: shish with fork() in WAMR and wasm3

### Idea

An interpreter keeps the guest's memory and call stack as ordinary data of the host process. A host
`fork()` therefore duplicates the whole guest, and `proc_fork` is a few lines:

```c
pid_t pid = fork();            /* both processes return into the interpreter */
*retptr = pid;                 /* 0 in the child */
return pid < 0 ? wasi_errno(errno) : 0;
```

The `asyncify_*` exports, which Wasmer uses for this, stay unused. This is a deduction from how the
interpreters work; step 3 is the test of it.

Consequences:

- Only a native host with `fork()` works: no browser, no Windows.
- External commands are the host's programs, run by `execve`. This is **no sandbox**.
- One host thread only: `fork()` copies just the calling one.

### Layout

A small C program, outside shish itself:

```
tools/wasix-host/
  wasix.c    the 57 imports as plain C functions over guest memory
  wamr.c     load, register, run with WAMR
  wasm3.c    the same with wasm3
```

Descriptors are identical on both sides: guest fd = host fd. That makes `fork`, `execve`, pipes and
redirections work without a translation table. The host therefore implements
`wasi_snapshot_preview1` itself and builds the runtime's own WASI off (`WAMR_BUILD_LIBC_WASI=0`), since
that keeps a separate descriptor table.

The host must translate errno values, open flags, signal numbers, and the `stat`, `termios` and
wait-status layouts. The layouts are in wasixcc's `include/wasi/api_wasix.h`.

### Steps

Each step ends with a check. WAMR comes first: it needs no change to the module.

| # | Work | Check |
| --- | --- | --- |
| 1 | `wamr.c`, every import a stub that prints its name and returns `ENOSYS` | the stubs list what startup calls |
| 2 | preview1: args, environ, clock, `fd_*`, `path_*`; preopen `/`; `getcwd`, `chdir` | `echo hi; echo *` |
| 3 | `proc_fork`, `proc_join`, `proc_exit2`, `proc_id`, `proc_parent` | `(echo sub); false & wait $!; echo $?` |
| 4 | `fd_pipe`, `fd_dup`, `fd_dup2`, fd flags, `path_open2` | `echo hi \| cat`, `x=$(echo a)`, `>file 2>&1` |
| 5 | `proc_exec4`: rebuild argv and envp from guest pointers | `/bin/ls`, `env` |
| 6 | signals: `callback_signal`, `proc_signal`, `proc_signals_*` | `trap 'echo t' INT; kill -INT $$` |
| 7 | `tty_get`, `tty_set` | interactive prompt, line editing, Ctrl-C |
| 8 | build shish with `-mno-simd128 -mno-relaxed-simd`, add `wasm3.c` | steps 2-7 under wasm3 |
| 9 | run `tests/*.sh` through the host | a list of failures, compared with wasmer |

Sockets return `ENOSYS`. Threads: `thread-spawn` fails, the futex and thread calls are stubs, until
step 1 shows that shish needs more.

### Open questions and risks

- **Signal delivery.** The host may only call `__wasm_signal` from inside an import, not from a host
  signal handler. A loop that calls no import would not see Ctrl-C. Whether wasm3 allows the nested
  call is unchecked.
- **wasm3 without SIMD.** Only a hello world was tested. Other features may still fail.
- **wasm3 and `env.memory`.** Loading works; that the imported memory is usable at run time is untested.
- **WAMR and `fork`.** Its bounds check uses guard pages and a signal handler; both should survive
  `fork()`, untested.
- **Is it worth it?** The plain WASI build already runs subshells and pipelines under WAMR
  ([wasm-runtimes.md](wasm-runtimes.md)). This host adds real processes: background jobs, signals
  and external programs.
