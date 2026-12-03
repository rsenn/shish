# WASI/WASIX builds and Wasmer package

## Outcome
build/wasi and build/wasix compile; shish with every builtin is packaged for the Wasmer registry.

## Acceptance checks
- build/wasi builds clean — manual `#wasi-builds`
- build/wasix builds clean — manual `#wasix-builds`
- the WASIX shish runs pipelines, subshells, digests and compressors under wasmer — manual `#wasix-runs`
- the .webc package builds and runs under wasmer — manual `#webc-runs`

## Approach
Stubs for libc calls the targets lack (`src/wasi/`, `src/wasix/`), WASIX toolchain flag in cmake, libarchive and zlib adjusted for wasixcc, packaging script `scripts/wasmer-package.sh`.

## Decisions
- The package ships the WASIX build: wasmer rejects the WASI build's legacy exception instructions.
- Publishing needs `wasmer login` and a namespace from the user; it is not done yet.

## Tasks
### Build
- [x] Fix build/wasi `{#fix-wasi}`
- [x] Fix build/wasix `{#fix-wasix}`
- [x] Enable compress/uncompress/digest builtins in cfg-wasix `{#builtins}`
- [x] Packaging script `{#package-script}`
### Test
- [x] Run the WASIX shish and the .webc under wasmer `{#run-wasmer}`
- [x] Publish to the Wasmer registry as rsenn/shish@0.10.0 `{#publish}`
- [x] Add the landing page (https://rsenn.github.io/shish/) as homepage in the package manifest `{#homepage}`
- [x] Publish 0.10.2 with the homepage and working README links (0.10.1 had dead doc links) `{#republish}`
- [x] Record the result, the open items and the wasi/wasmer defect in TODO.md, BUGS and doc/wasm.md `{#document}`
