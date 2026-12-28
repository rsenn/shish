# shish index (read this first; paths relative to repo root)
Sub-indexes: src/INDEX.md (the shell), lib/INDEX.md (primitives), text/INDEX.md (regex, sed, awk), tools/INDEX.md (AST and trace tools), doc/INDEX.md, notes/INDEX.md, scripts/INDEX.md, web/INDEX.md, experiments/INDEX.md

Jump targets (open directly, no search needed):
- node types, `enum kind`, `union node`, tree_* prototypes: src/tree.h
- parser: src/parse.h; evaluator: src/eval.h; word expansion: src/expand.h; redirection: src/redir.h
- binary AST format: src/tree_ser.h; tree -> JSON: src/ast.h, src/ast/ast_node.c
- main(): src/sh.c (shish), src/shparse.c, src/shformat.c
- AST tools (JavaScript): tools/INDEX.md has exports, node fields and C counterparts

Task -> files:
- configure and build: CMakeLists.txt, cmake/*.cmake, cfg-cmake.sh (cfg-* helpers), CLAUDE.md "Build"
- autotools: configure.ac, Makefile.in, build.mk.in, */Makefile.in, autogen.sh, cfg-autotools.sh
- which builtins exist: cmake/Builtins.cmake, cmake/BuiltinGroups.cmake, src/builtin/builtins.map
- third-party libraries: cmake/Deps.cmake, cmake/LibArchive.cmake, cmake/Digest.cmake, cmake/deps/, cmake/patches/
- web and WASM: web/ (pages, WASI host), tests/wasi-host*.test.js, doc/wasm.md, doc/wasi-host.md
- syntax tree tools: tools/shast*.js (doc/man/shast.pod), tools/trace2seq
- tests: tests/*.sh (ctest), tests/fixed.sh (one case per fix), tests/posix/, tests/yash/, tests/common.sh
- known defects, roadmap, history: BUGS, TODO.md, ChangeLog, fixes/
- design notes: doc/

cmake/:
cmake/Builtins.cmake 309 - builtin list and source lookup
cmake/BuiltinGroups.cmake 36 - ENABLE_<GROUP>_BUILTINS
cmake/Checks.cmake 1025 - compiler and feature checks
cmake/Functions.cmake 594 - generic helpers
cmake/Deps.cmake 918 - library dependencies
cmake/LibArchive.cmake 143
cmake/Digest.cmake 50
cmake/libowfat.cmake 32 - lib/ as a library
cmake/Options.cmake 127
cmake/Targets.cmake 65 - stripping
cmake/Report.cmake 121 - configuration summary
cmake/Pedantic.cmake 42 - warning flags
cmake/WasiSdk.cmake 53
cmake/toolchain-wasix.cmake 12
cmake/emscripten/ - Emscripten files

web/:
web/wasi-host.js 1893 - WASI host for the browser and bun
web/wasi-host-idb.js 68 - IndexedDB storage
web/index.html 62 - shish (wasm) page
web/runtests.html 126 - test suite page
web/testworker.js 45

tools/:
tools/shast.js 303 - convert between JSON and binary AST (command line)
tools/ast/binary.js 553 - binary AST reader and writer
tools/ast/json.js 60 - JSON, JSON5, NDJSON text
tools/shast-lib.js 584 - dump of a binary AST
tools/ast/printer.js 543 - AST -> shell source
tools/ast/visitor.js 22 - visitor pattern over the JSON tree
tools/transform/herestring.js 91 - here-string -> here-document
tools/transform/procsubst.js 127 - process substitution -> named pipes
tools/transform/append.js 45 - name+=word -> name=${name}word
tools/transform/dollarquote.js 53 - $'...' -> "$(printf ...)"
tools/ast/stats.js 375 - tree statistics
tools/trace2seq 80 - SHISH_TRACE log -> process tree

tests/:
tests/common.sh 100 - assert_* and summary
tests/fixed.sh 7586 - regression cases
tests/dollar-single-quotes.sh 157 - POSIX 2.2.4 $'...' conformance
tests/run-tst.sh 65 - runs posix/ and yash/ files
tests/builtin-matrix.sh 58 - each extra builtin alone
tests/binary-ast.sh 295
tests/harness.sh 86
tests/ast_harness.sh 31
tests/shutil.js 107 - Emscripten library
tests/harness-reactor.js 122 - shish-reactor.wasm
tests/ast-harness-contract.js 52
tests/builtin-*.sh - one file per builtin
tests/term-*.sh - interactive editing
tests/wasi-host*.js, tests/web-tty.test.js - the WASI host
tests/lib/, tests/utils/, tests/wordlist/ - helpers and unit tests

scripts/:
scripts/build-msys-cross.sh 340 - MSYS cross compilers
scripts/get-msys-packages.sh 169
scripts/wasmer-package.sh 76
scripts/wasi-host-sync.sh 32
