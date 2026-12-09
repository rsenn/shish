# shish on WebAssembly

shish compiles to a 184 KB `.wasm` module. That is a whole POSIX-ish
shell — pipelines, functions, parameter expansion, arithmetic,
redirections — running in a browser tab, a serverless worker, or any
WASI runtime, with no process and no container underneath it.

Try it in the [playground](../play.html).

## Emscripten (browser, with JS glue)

```sh
CC=emcc CXX=em++ cmake -S . -B build/emscripten \
  -DCMAKE_TOOLCHAIN_FILE="$(dirname "$(which emcc)")/cmake/Modules/Platform/Emscripten.cmake" \
  -DCMAKE_EXE_LINKER_FLAGS="-s WASM=1 -sEXPORTED_RUNTIME_METHODS=['callMain'] -sINVOKE_RUN=0" \
  -DCMAKE_EXECUTABLE_SUFFIX=".html" -DENABLE_SHARED=OFF -DENABLE_PIC=FALSE
cmake --build build/emscripten -j
```

That produces `build/emscripten/shish.js` and `shish.wasm`. Add
`-DENABLE_ALL_BUILTINS=ON` (see [Builtins](builtins.md)) to also get
`cat`/`mkdir`/`grep`/`sed`/etc. as in-process builtins instead of just the
minimal/default set — this is what the [playground](../play.html) itself
is built with (`build/emscripten-all/`: 184 KB core + 63 KB of extra
builtins = 247 KB); the
[site's `files` config](https://github.com/rsenn/rsenn/blob/main/sites/shish/site.config.js)
copies straight from that directory, so rebuild it there before publishing.
The linker flags above already pass what the glue needs:

```
-sEXPORTED_RUNTIME_METHODS=['callMain'] -sINVOKE_RUN=0
```

so the module loads without running anything, and each script is one
`callMain()`:

```html
<script>
  var Module = {
    print: function (line) { output(line); },
    printErr: function (line) { output(line); },
    onRuntimeInitialized: function () { ready(); },
  };
</script>
<script src="shish.js"></script>
<script>
  function run(script) {
    try {
      Module.callMain(['-c', script]);
    } catch (e) {
      // exit() unwinds the wasm stack by throwing; that is not an error
      if (!(e && e.name === 'ExitStatus')) throw e;
    }
  }
</script>
```

`web/index.html` in the repo is exactly this, in 60 lines.

### What works, and what does not

Everything that does not need a process does. Expansion, arithmetic,
control flow, functions, here-documents, variables, the file-utility
builtins against Emscripten's in-memory filesystem.

What cannot work in the browser is anything that forks: pipelines between
two external commands, background jobs, `$(...)` that runs a program.
There are no processes to fork. Compile the utilities you need in as
[builtins](builtins.md) and they run in-process instead.

## WASI (wasmtime, wasmer, Node, webassembly.sh)

Needs [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) (tested with 34,
`/opt/wasi-sdk`; set `WASI_SDK_PREFIX` otherwise):

```sh
. ./cfg-cmake.sh
cfg-wasi                       # writes build/wasi/, MinSizeRel, all builtins
cmake --build build/wasi -j
```

<<<<<<< HEAD
This produces `build/wasi/shish`, a `wasm32-wasip1` module: 1.1 MB with every
=======
This produces `build/wasi/shish.wasm`, a `wasm32-wasip1` module: 1.2 MB with every
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
builtin, including `gzip`, `xz`, `zstd` and the other compressors. Each
compression codec has its own switch (`-DLIBARCHIVE_GZIP`, `_BZIP2`, `_LZ4`,
`_LZMA`, `_ZSTD`, `_LZO`, all `ON`); a codec that is off is not built and its
builtins are not compiled in. With zstd, lz4, lzo and bzip2 off, the module is
585 KB:

```sh
cfg-wasi -DLIBARCHIVE_ZSTD=OFF -DLIBARCHIVE_LZ4=OFF -DLIBARCHIVE_LZO=OFF -DLIBARCHIVE_BZIP2=OFF
```

A configure that is repeated in an existing `build/wasi` can keep a stale
toolchain choice; delete the directory before changing the toolchain. liblzma
is built single-threaded there (`XZ_THREADS=no`), as WASI has no threads or
signal masks. wasi-libc
has no `fork`, `exec`, `wait`, `termios`, `pwd` or `sigaction`, so
`src/wasi/wasi_compat.h` (force-included on this target only) supplies
stubs that fail the way a system without the feature does. The build also
links wasi-libc's `-lwasi-emulated-{signal,getpid,process-clocks,mman}`.

<<<<<<< HEAD
=======
The module imports only `wasi_snapshot_preview1` (28 functions) and exports `_start`
and `memory`. `cfg-wasi` and `cfg-wasix` build with `BUILD_AST_HARNESS=ON`, so
`--ast-harness` works in the module (see [ast-harness.md](ast-harness.md)). A configure in an
old `build/wasi` that was made with another toolchain keeps its system name and
its bundled-library sub-builds: remove everything but `downloads-static` first.

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
### Runtime requirement: WebAssembly exceptions

`setjmp`/`longjmp` carry subshells, pipelines, functions, `break` and
`return`, and wasi-sdk implements them with WebAssembly exception handling
<<<<<<< HEAD
(the `exnref` form; the older opcodes are no longer emitted). The engine
must support it:

```sh
node --experimental-wasm-exnref run.mjs build/wasi/shish -c 'echo hello'   # Node 23
=======
(the legacy `try`/`delegate`/`throw` opcodes in the current wasi-sdk build; checked with wasm-objdump). The engine
must support it:

```sh
node --experimental-wasm-exnref run.mjs build/wasi/shish.wasm -c 'echo hello'   # Node 23
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
```

Node 24+, recent wasmtime and browsers that ship `exnref` need no flag.
Whether a given host supports it has to be checked per host: if it does
not, instantiation fails before any shell code runs.

### webassembly.sh

Tested with Chrome 152: run `wapm upload` in the terminal, choose
<<<<<<< HEAD
`shish.wasm` (rename `build/wasi/shish` to that), then `shish -c 'echo hi'`.
=======
`shish.wasm` (`build/wasi/shish.wasm`), then `shish -c 'echo hi'`.
>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
Functions, subshells, `break` and pipelines between builtins work there.

Plain `shish` starts, but is not a usable interactive shell: webassembly.sh
gives a WASI program no terminal, and answers every read from standard input
with a browser `prompt()` dialog ("Please enter text for stdin:"), one line
at a time, with no prompt line and no editing. Use `-c` there. An interactive
page needs its own terminal front end (see the roadmap).

### What works on WASI

Everything that does not need another process: expansion, arithmetic,
control flow, functions, here-documents, `$(...)` of builtins, pipelines
between builtins and subshells (they run in-process), redirections, and
the file utilities that are compiled in as builtins.

### What does not

- External commands (`sort`, `/bin/sh`, ...) and background jobs (`&`)
  need `fork`: they print `<cmd>: Function not implemented` and give
  status 1. Compile the utilities you need in as [builtins](builtins.md).
- No job control, no terminal handling (`tcgetattr` reports "not a tty"),
  no `/etc/passwd` (`~user` does not expand), a single anonymous user.
- No working directory to change: `cd` fails, relative paths resolve only
  where the host provides a cwd. `ulimit` reports "not supported".
- Files are visible only through the host's preopened directories.

<<<<<<< HEAD
=======
## WASIX (wasmer)

[WASIX](https://wasix.org) is WASI plus the POSIX parts WASI lacks: `fork`, `exec`, pipes, signals,
threads and a terminal. `shish` built for it forks for real, so pipelines of external commands, `&` and
`wait` work, and there are no `src/wasi/` stubs for those. It needs `wasixcc` and a `wasmer` to run it.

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
- `compress`, `uncompress` and `digest` stay `AUTO` (off) under `-DENABLE_ALL_BUILTINS=ON`; `cfg-wasix`
  turns them on with `-DBUILTIN_COMPRESS=ON -DBUILTIN_UNCOMPRESS=ON -DBUILTIN_DIGEST=ON` (`gzip`, `xz`,
  `md5sum`, ... are their command names).
- Run through `wasmer` 7.5.0: pipelines, subshells, `&`/`wait` (child pid 2), `sha256sum`, `xz` and `gzip`
  round trips work. The `build/wasi` binary does not run there (see BUGS). The interactive prompt is untried.

### The Wasmer package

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

>>>>>>> df38733ad9045b76e8bc3f0a857c541983bb76fa
## Why put a shell in WebAssembly

- **Documentation and tutorials that actually run.** A shell prompt on a
  docs page, doing real work, with no backend to keep alive.
- **Agent UIs.** A browser-side coding assistant can run its shell
  commands in the tab, against a virtual filesystem, without a container
  per session — see [Agent sandboxes](agents.md).
- **Edge and serverless.** A 184 KB module is a plausible unit of
  deployment where a container image is not.
- **Teaching and testing.** The same shell binary in CI, in the
  container, and in the browser means one behaviour to learn.
