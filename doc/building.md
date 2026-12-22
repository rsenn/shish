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
| `BUILD_SHPARSE2AST` | `OFF` | build the AST dumper |
| `DO_CONFORMANCE_TESTS` | `ON` | register `tests/posix/*.tst` with CTest |
| `DO_YASH_TESTS` | `OFF` | register `tests/yash/*.tst` too |
| `ENABLE_TRACE` | `OFF` | the `SHISH_TRACE` evaluator trace, in any build type (see [Tracing](debug-output.md)) |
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
