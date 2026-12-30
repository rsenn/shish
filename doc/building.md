# Building

shish builds with CMake (the primary path) or autotools. Both produce the
same two programs:

- `shish` — the shell
- `shformat` — a pretty-printer that reuses the shell's own parser

## CMake

There is no top-level out-of-tree convention beyond `build/<host-triple>/`,
one directory per toolchain:

```sh
triplet=$(gcc -dumpmachine)
cmake -S . -B build/$triplet
cmake --build build/$triplet -j
```

Extra `-D` flags on the `cmake -S`/`-B` line configure the same layout:

```sh
cmake -S . -B build/$triplet -DCMAKE_BUILD_TYPE=Release -DLINK_STATIC=ON -DENABLE_LTO=ON
cmake --build build/$triplet -j
```

### Cross-compiling

Each target below is a plain CMake configure against a different
compiler, into its own build directory. musl, dietlibc and tcc need only
a `CC` override:

```sh
CC=musl-gcc cmake -S . -B build/x86_64-linux-musl -DENABLE_SHARED=OFF
cmake --build build/x86_64-linux-musl -j
```

WebAssembly needs a toolchain file that ships with the compiler itself
(see [WebAssembly](wasm.md) for the full flag set: Emscripten, wasi-sdk with
`cfg-wasi`, and freestanding `wasm32`). Windows (mingw), MSYS2, ARM64 Linux and Android
need a `-DCMAKE_TOOLCHAIN_FILE=...` pointing at a toolchain file this
repo does not ship (it depends on where the target sysroot lives on the
machine doing the cross-build) -- `cfg-cmake.sh` in the repo root is the
authoritative reference for the exact flags each of these targets needs.

| target | needs |
|---|---|
| musl, dietlibc, tcc | `CC` override only |
| Windows (mingw), MSYS2, ARM64 Linux, Android/Termux | a `-DCMAKE_TOOLCHAIN_FILE` |
| WebAssembly (Emscripten, wasi-sdk or freestanding `wasm32`) | the compiler's own toolchain file |

### Windows (mingw)

mingw's `<signal.h>` defines no `sigaction`/mask API at all, so real
signal disposition changes (`trap CMD INT`, and anything else that
goes through `sig_action()`) always fail there -- honestly, not
silently: `sig_action()`/`sig_push()`/`sig_catch()` all return failure
rather than pretending to succeed. Signal *name*/*number* lookup
(`sig_name`, `kill -l`) is unaffected and works normally.

The `kill` builtin can still actually terminate a process: `kill`/
`kill -9`/`kill -TERM` go through `TerminateProcess`. Any other
signal name/number fails honestly instead of pretending to deliver
it -- there's no Windows equivalent for `SIGSTOP`/`SIGCONT`/etc.
`kill %job` only ever reaches a job's leading process, not its whole
process group (no real process groups exist on this platform yet).

Interactive job control (background/foreground job tracking, `Ctrl-Z`
suspend/resume, `fg`/`bg`) is off on this platform: Windows' console
model has no controlling-terminal or foreground-process-group concept
to build it on. Every job runs synchronously in the foreground instead
-- `set -m` is a no-op there.

### Options

| option | default | effect |
|---|---|---|
| `CMAKE_BUILD_TYPE` | `MinSizeRel` | any `*Deb*` value also sets `BUILD_DEBUG=ON` |
| `LINK_STATIC` | `OFF` | static-link both programs |
| `ENABLE_LTO` | `AUTO` | link-time optimisation; `AUTO`: on for `MinSizeRel`, `Release`, `RelWithDebInfo` and `BUILD_MINIMAL`, if the toolchain can link it |
| `BUILD_MINIMAL` | `OFF` | smallest dynamically linked binary: libc regex, `-fno-builtin`, LTO; builtins are chosen separately |
| `WARN_WERROR` | `OFF` | warnings are errors |
| `USE_EFENCE` | `OFF` | link Electric Fence (debug builds) |
| `BUILD_SHFORMAT` | `ON` | build the pretty-printer |
| `BUILD_SHPARSE` | `OFF` | build `shparse`, the AST dumper and binary-AST tool |
| `BUILD_BINARY_AST` | `OFF` | binary AST: `shish` and `shformat` read a file or stdin that starts with the binary AST magic (no parsing), `shparse -S`/`-D` write and print one; about 8.5 KB more in `shish` |
| `INSTALL_TOOLS` | `OFF` | also install `tools/shast*.js` to `share/shish/tools` (run with `qjsm`, `node`, `bun` or `deno`) |
| `DO_CONFORMANCE_TESTS` | `ON` | register `tests/posix/*.tst` with CTest |
| `DO_YASH_TESTS` | `OFF` | register `tests/yash/*.tst` too |
| `ENABLE_TRACE` | `OFF` | the `SHISH_TRACE` evaluator trace, in any build type (see [Tracing](debug-output.md)) |
| `ENABLE_POSIX_2024` | `ON` | what POSIX.1-2024 added to the shell language: `$'...'` and `;&` in `case`; off, `$'` is a `$` and a single quote, `;&` a syntax error |
| `ENABLE_PARAM_RANGE` | `AUTO` | the non-POSIX `${v:off:len}`; `AUTO` is off with `BUILTINS=posix` or `minimal` |
| `ENABLE_PARAM_REPLACE` | `AUTO` | the non-POSIX `${v/pat/rep}`, `//`, `/#`, `/%`; `AUTO` as above |
| `LIBARCHIVE_GZIP` `_BZIP2` `_LZ4` `_LZMA` `_ZSTD` `_LZO` | `ON` | one compression codec each, for `compress`/`uncompress` (see [Builtins](builtins.md)) |

Builtins are selected at configure time — see [Builtins](builtins.md).

## Autotools

```sh
./autogen.sh        # only from a VCS checkout
./configure
make
make install
```

`configure` looks for dietlibc under `/opt/diet` and `/usr/diet` and uses
it when it finds it. `configure --enable-builtins="..."` selects the
builtin set; `configure.ac` holds the master list.

## Tests

```sh
cd build/$triplet
ctest                       # everything
ctest -R if.sh -V           # one file, verbose
```

CTest runs every `tests/*.sh` through the freshly built shell, plus the
POSIX conformance suite. [Conformance](conformance.md) explains the two
`.tst` suites and how to run a single file without a rebuild.

## The same switches with autotools

CMake's defaults apply to CMake only: with `./configure` everything below is off (`shformat`, mmap and libarchive on).

| CMake | configure |
|---|---|
| `PROGRAM_NAME` | `--program-name` |
| `ENABLE_JOB_CONTROL` | `--disable-job-control` |
| `ENABLE_LINE_EDITING` | `--disable-line-editing` |
| `ENABLE_HISTORY` | `--disable-history` |
| `LINK_STATIC` | `--enable-static` |
| `BUILD_MINIMAL` | `--enable-minimal` |
| `ENABLE_LTO` | `--enable-lto` |
| `MINSIZE_STRIP` | `--enable-strip` |
| `BUILD_DEBUG` | `--enable-debug` |
| `ENABLE_TRACE` | `--enable-trace` |
| `WARN_WERROR` | `--enable-werror` |
| `USE_UTF8` | `--enable-utf8` |
| `USE_MMAP` | `--disable-mmap` |
| `USE_SYSTEM_REGEX` | `--enable-system-regex` |
| `BUILD_AST_HARNESS` | `--enable-ast-harness` |
| `BUILD_SHFORMAT` | `--disable-shformat` |
| `BUILD_SHPARSE` | `--enable-shparse` |
| `USE_EFENCE` | `--with-efence` |
| `LIBARCHIVE_GZIP`, `_BZIP2`, `_LZ4`, `_LZMA`, `_ZSTD`, `_LZO` | `--without-zlib`, `-bzip2`, `-lz4`, `-lzma`, `-zstd`, `-lzo2` |
| `BUILTINS=posix`, `BUILTINS=minimal` | `--enable-posix-builtins`, `--enable-minimal-builtins` |
| `BUILTIN_<NAME>=ON` / `OFF` | `--enable-builtins=LIST` / `--with-disabled-builtins=LIST` |

No autotools counterpart: the WebAssembly targets (`WASI_TTY`, `BUILD_SHUTIL_WASM`, `BUILD_HARNESS_REACTOR`), the test
switches (`DO_*`) and `LIBARCHIVE_BUNDLED` (autotools uses the system's libarchive).

## Branding

`-DPROGRAM_NAME=wtfsh` (configure: `--program-name=wtfsh`) names the shell `wtfsh`: the binary and package, the
`--version` line, the help texts, the temporary file prefix and the trace variables (`WTFSH_TRACE`, ...). `shformat`,
source comments and the documentation keep their names.

## Leaving subsystems out

All three are on by default; turning one off makes the shell smaller.

| Switch | what goes |
|---|---|
| `ENABLE_JOB_CONTROL=OFF` | monitor mode (`set -m` does nothing), terminal hand-over, job banners, `jobs fg bg`. `&`, `wait`, `$!` and `kill %N` stay: the process table is what runs every command |
| `ENABLE_LINE_EDITING=OFF` | the editor, completion and history browsing; the terminal's own line input is used |
| `ENABLE_HISTORY=OFF` | the history store and the `history` builtin |
