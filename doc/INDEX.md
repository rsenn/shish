# doc/ index (read this first; paths relative to doc/)
User documentation, design documents and plans. Plans carry their own "Status:" line.

User documentation:
- building.md - toolchains, options, cross-compilation
- syntax.md - shell syntax: supported, front end only, options, gaps
- builtins.md - what is built in, how to choose
- conformance.md - test suites and scores
- containers.md, agents.md - shish as a container or AI agent shell
- wasm.md - emscripten and WASI builds
- wasix.md - WASIX build, Wasmer package, plan for fork() in wasm3 and WAMR
- debug-output.md - SHISH_TRACE
- interrupt.md - Ctrl-C and AbortSignal for running builtins
- man/shish.pod, man/shast.pod - manual pages

Designs of what exists:
- binary-ast.md - binary AST format
- ast-serialization.md - AST as JSON and NDJSON
- ast-harness.md - harness mode
- file-interception.md - file access interception and virtual fds
- directory-walk.md - lib/dirlist, lib/walk
- path-lib.md - path library assessment and design
- wasi-host.md - web/wasi-host.js
- wasm-runtimes.md - shish-web.wasm in qjsm (wasm3, WAMR)
- getopt-long.md - long options and --help
- proposal-no-setjmp.md, refactor-no-setjmp.md - evaluating without setjmp

Plans and drafts:
- append-assign.md - name+=word (shelved)
- maywrite.md - static check: can a script write? (planned)
- case-fallthrough.md - `;&` in case (planned)
- case-fallthrough-report.md - status of the ;& task (2026-12-30)
- builtins-async.md - suspending builtins
- builtins-plan.md - builtins an LLM is likely to use
- complete-plan.md - user-defined completions (locked, do not implement)
- fs-layer-plan.md - transparent file system layer
- tar-plan.md, archivers.md - tar and the shared archiver code
- zero-copy-chain.md - zero-copy filter chain

Reference: arith.ebnf, bash.bnf (grammars), posix/ (P1003.2 draft 11.2 sections, shell.y)
