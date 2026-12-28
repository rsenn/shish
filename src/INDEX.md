# src/ index (read this first; paths relative to src/)
The shell itself. One function per file: <module>/<module>_<verb>.c, one header per module: <module>.h.

Programs: sh.c (shish), shformat.c (pretty-printer), shparse.c (script -> JSON / binary AST)

Node types (`enum kind`, `struct n*`, `union node`, tree_* prototypes): tree.h (src/tree.h), functions in tree/

Task -> files:
- startup, main loop, shell state: sh.c, sh/sh_init.c, sh/sh_loop.c, sh/ (sh.h)
- tokens and grammar: parse/ (parse.h), entry: parse/parse_program.c, parse/parse_list.c; list loop: parse/parse_more.c, parse/parse_end.c; tokens: parse/parse_gettok.c
- input, aliases, locations: source/ (source.h); push a string or file: source/source_buffer.c, source/source_file.c
- syntax tree: tree/ (tree.h), back to text: tree/tree_cat.c, binary AST: tree/tree_serialize.c, tree_deserialize.c (tree_ser.h)
- tree -> JSON: ast/ (ast.h, json.h)
- running a tree: eval/ (eval.h)
- word expansion: expand/ (expand.h), field splitting and globbing: wordlist/, arithmetic: expr/, expand/expand_arith*.c
- command lookup and execution: exec/ (exec.h)
- descriptors and redirection: fd/, fdtable/, fdstack/, redir/
- variables: var/, vartab/ (var.h, vartab.h)
- jobs, traps, interrupts: job/, builtin/builtin_trap.c (trap.h), interrupt/ (interrupt.h)
- interactive line: term/ (editing, completion, vi mode), history/, prompt/
- builtins: builtin/ (shell), builtin/core/ (coreutils), builtin/extra/, builtin/filter/; table: builtin/builtins.map, builtin/builtin_table.c
- stream filters chained in one process: filter/ (filter.h)
- tar, cpio, zip: archive/ (archive.h, libarchive)
- AI harness: harness/ (harness.h, doc/ast-harness.md)
- Emscripten / WASI library API: shutil/, wasi/
- evaluator trace: trace/ (trace.h)

Key files:
sh.c 571 - main() of shish, option parsing
shparse.c 550 - main() of shparse
shformat.c 230 - main() of shformat
tree.h 458 - node types and structs
parse.h 403 - parser state and entry points
eval/eval_simple_command.c 422 - one simple command
eval/eval_pipeline.c 980 - pipelines, forks, lastpipe
exec/exec_program.c 374 - fork and execve
expand/expand_param.c 670 - ${...}
expand/expand_param_replace.c 57 - ${v/pat/rep}
tree/tree_cat.c 735 - tree -> shell text
builtin/builtin_trap.c 1099 - trap and signal dispatch
builtin/filter/builtin_tar.c 1607 - tar
builtin/filter/builtin_grep.c 980
builtin/extra/builtin_find.c 964
builtin/core/builtin_ls.c 834
term/term_complete.c 838 - tab completion
