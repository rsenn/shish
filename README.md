# shish

A small POSIX-ish shell in C. One static binary, no `stdio`, no `printf` —
around 197 KB stripped, and it compiles to 184 KB of WebAssembly that runs
in a browser tab.

```sh
shish -c 'for f in *.c; do echo "${f%.c}"; done'
```

- **Small.** 197 KB stripped on x86-64 (dash 127 KB, bash 1.4 MB,
  busybox 2.0 MB), built against an in-tree copy of
  Felix von Leitner's libowfat (`lib/`) instead of the C library's
  formatted I/O.
- **Self-contained.** `cat`, `cp`, `mv`, `rm`, `mkdir`, `mktemp`, `ln`, `chmod`,
  `basename`, `dirname`, `uname`, `which` and friends are compile-time
  builtins. A script can run with `PATH=` empty and no `/bin` at all.
- **Portable.** CMake cross-build presets for glibc, musl, dietlibc,
  mingw32/64, MSYS, Android, Termux, aarch64, Emscripten and WASI.
- **Auditable.** ~26 k lines of C, one function per file, no dynamic
  language runtime, no history file, no startup file it did not ask for.

## Status

shish is **alpha, and not a drop-in `/bin/sh`**. It runs the shell
language — pipelines, redirections, functions, `case`, loops, parameter
expansion, arithmetic, job control, traps — and it passes 6151 cases of
yash's POSIX conformance suite and fails 7 (another 6103 need a controlling
terminal and are skipped); known defects are listed in [`BUGS`](BUGS). Do not put it under `init` yet.

See [Conformance](doc/conformance.md) for what actually works today, and
[`TODO.md`](TODO.md) for what is being fixed next.

## Build

```sh
triplet=$(gcc -dumpmachine)
cmake -S . -B build/$triplet
cmake --build build/$triplet -j
```

That produces `shish` (the shell) and `shformat` (a pretty-printer that
reuses the parser). See [Building](doc/building.md) for cross-compiling,
static linking, and picking which builtins get compiled in.

## Documentation

| | |
|---|---|
| [Building](doc/building.md) | toolchains, options, cross-compilation |
| [Builtins](doc/builtins.md) | what is built in, and how to choose |
| [Containers](doc/containers.md) | a shell layer that is one file |
| [Agent sandboxes](doc/agents.md) | shish as an AI harness's `/bin/sh` |
| [WebAssembly](doc/wasm.md) | emscripten and WASI builds |
| [Syntax](doc/syntax.md) | supported shell syntax, options and gaps |
| [POSIX gaps](doc/posix-gaps.md) | differences from POSIX.1-2008, 2017 and 2024 |
| [Conformance](doc/conformance.md) | test suites and current scores |
| [Debug output](doc/debug-output.md) | `TRACE()` and `SHISH_TRACE`: following the evaluator |
| [Interrupts](doc/interrupt.md) | Ctrl-C and `AbortSignal`: stopping a running builtin, `interrupt_poll()` |

## How it fits together

    src/sh.c main() -> sh_loop() -> parse_list() -> union node tree -> eval_tree() -> eval_node()
    simple command:    expand words -> redirect -> exec_hash() -> exec_command()
                       -> builtin (builtin_table[]), function or program (fork/execve)
    "$(...)":          word expansion calls eval_tree() again
    shformat, shparse: the same parser, then tree_cat() or ast_tree() / tree_serialize()

- State: `struct env *sh` ([`src/sh.h`](src/sh.h): options, arguments, cwd, exit status), `fdtable[]` and
  `fdstack` ([`src/fdtable.h`](src/fdtable.h), [`src/fdstack.h`](src/fdstack.h)), variables
  ([`src/vartab.h`](src/vartab.h)), jobs ([`src/job.h`](src/job.h)), `functions` (eval_function.c).
- No global state and no system calls: [`lib/byte/`](lib/byte/), [`lib/fmt/`](lib/fmt/),
  [`lib/scan/`](lib/scan/), [`lib/strview/`](lib/strview/), [`lib/utf8/`](lib/utf8/).

## Where things are

| Part | Start at |
|---|---|
| startup, options | [`src/sh.c`](src/sh.c) `main()` |
| main loop | [`src/sh/sh_loop.c`](src/sh/sh_loop.c) `sh_loop()` |
| parser | [`src/parse/parse_list.c`](src/parse/parse_list.c) |
| syntax tree | [`src/tree.h`](src/tree.h) `union node` |
| evaluation | [`src/eval/eval_node.c`](src/eval/eval_node.c) |
| word expansion | [`src/expand/expand_args.c`](src/expand/expand_args.c) |
| redirection | [`src/redir/redir_eval.c`](src/redir/redir_eval.c) |
| command lookup, execution | [`src/exec/exec_search.c`](src/exec/exec_search.c), [`src/exec/exec_command.c`](src/exec/exec_command.c) |
| builtin table | [`src/builtin/builtin_table.c`](src/builtin/builtin_table.c) |
| pipelines, jobs | [`src/eval/eval_pipeline.c`](src/eval/eval_pipeline.c), [`src/job/`](src/job/) |
| interactive line editing | [`src/term/`](src/term/) |

## Source layout

[`INDEX.md`](INDEX.md) says which files to read for a task. Each tree has its own:

| | |
|---|---|
| [`src/INDEX.md`](src/INDEX.md) | the shell |
| [`lib/INDEX.md`](lib/INDEX.md) | primitives |
| [`text/INDEX.md`](text/INDEX.md) | regex, sed, awk |
| [`tools/INDEX.md`](tools/INDEX.md) | syntax tree and trace tools |
| [`doc/INDEX.md`](doc/INDEX.md) | documentation, designs and plans |
| [`notes/INDEX.md`](notes/INDEX.md) | working notes |
| [`scripts/INDEX.md`](scripts/INDEX.md) | build and maintenance helpers |
| [`web/INDEX.md`](web/INDEX.md) | browser pages and the WASI host |
| [`experiments/INDEX.md`](experiments/INDEX.md) | prototypes |

## Name

`sh-ish`, because it is derived from `sh`; `shisha`, the water pipe, since
shells and pipes are related topics; and shish kebab, which is a nice
Turkish meal.

## Licence

GPL v2 — see [`COPYING`](COPYING). `lib/` is a copy of Felix von
Leitner's libowfat, under its own terms.
