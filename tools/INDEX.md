# tools/ index (paths relative to tools/)
Everything about the files here; read this before opening any of them.

The *.js files are ES modules for qjsm, node, bun and deno. Only shast.js and dryrun.js do file and process I/O,
the rest are pure functions on JSON values and Uint8Array (usable in a browser). trace2seq is POSIX sh.

## Data flow

    script --shparse--> JSON tree --toBinary--> binary AST --> shish FILE (runs it)
                          ^    |  <--toJSON----
          transform/*.js -+    +--print--> shell source

shparse is the C program ../src/shparse.c (-DBUILD_SHPARSE=ON). shast.js finds it in $SHPARSE or PATH.

## Files

| file | lines | exports | what |
|---|---|---|---|
| shast.js | 401 | (command line) | options in main(), usage in HELP, script input via parseScript() |
| ast/binary.js | 602 | toBinary toStream toJSON chunks isBinary KINDS SCHEMA MAGIC | binary AST reader and writer |
| ast/json.js | 61 | parseText stringify | JSON, JSON5, NDJSON text |
| ast/printer.js | 552 | print layout | JSON tree -> shell source; `hooks` colour or restyle the output |
| ast/stats.js | 375 | stats format blobInfo | counts of nodes, commands, expansions, atoms |
| ast/visitor.js | 22 | visit | bottom-up rewrite: `visit(tree, { kind: node => node })` |
| shast-lib.js | 584 | dump | objdump-like listing of a binary AST (shast.js -d, -k) |
| transform/herestring.js | 91 | herestringToHeredoc | `<<<w` -> here-document |
| transform/procsubst.js | 127 | procsubstToFifo | `<(l)` `>(l)` -> named pipes |
| transform/append.js | 45 | appendToAssign | `x+=w` -> `x=${x}w` |
| transform/dollarquote.js | 53 | dollarQuoteToPrintf | control characters -> `"$(printf ...)"` |
| dryrun.js | 60 | (command line) | what shell tool calls would change: shish.wasm over a copy-on-write directory; qjsm or node |
| dryrun/run.js | | createSandbox | one call: trace -> ok/unknown, changes since the pre-images |
| dryrun/wasi.js | | createWasi normalize Exit | WASI preview1 imports over a vfs.js provider |
| dryrun/overlay.js | | createOverlay | MemoryProvider over one read-only host directory |
| dryrun/formats.js | | jsonChanges toolCalls merge unifiedDiff stat | output formats (pure, any runtime) |
| dryrun/edits.js | | editsFor hunks lines | old_string/new_string list (pure, any runtime) |
| maywrite.js | 172 | (command line) | is a script provably read-only? runs shparse, static AST check; qjsm or node |
| maywrite/analyze.js | 439 | analyze | pure: JSON AST -> list of writes; walks every child of every node |
| maywrite/commands.js | 229 | classify, check* | pure: command table and by-argument safety checks |
| trace2seq | 80 | (command line) | SHISH_TRACE log -> process tree, `-c EVENT` count, `-s` Mermaid |

## Command line

    shast.js [MODE] [OPTIONS] [FILE | -]     input: binary AST (magic), JSON ("[" or "{"), else a script

| mode | output |
|---|---|
| -b, -T | binary AST, stream of one blob per command |
| -j | JSON (default for binary input) |
| -s | shell source (default otherwise); --heredoc --procsubst --append --dollar-quotes rewrite, --layout keeps positions |
| -d, -k | dump; -f flags, --node-names[=column], --number-branches, --color, --no-color |
| -t | trace of `shish -n` ($SHISH, needs ENABLE_TRACE) |
| --stats, --stats=json | statistics, --top N |

Output options: -P no positions, -I inline strings, -m minified, -w N indent, -o FILE.

## dryrun.js

Needs qjsm (qjs-modules `vfs`) or node 26.12+ run with `--experimental-vfs`, and a WASI build with the trace and the file builtins:

    cmake -S . -B build/wasm32-unknown-wasi -DENABLE_TRACE=ON "-DBUILTINS=coreutils textutils"
    cmake --build build/wasm32-unknown-wasi --target shish
    qjsm tools/dryrun.js -C DIR -c 'sed -i s/a/b/ f'        # --async events, or -f json|calls|diff|stat; -C takes a zip or its URL too; tests: tests/dryrun.sh, tests/dryrun-zip.sh (with dryrun-apply.js)

## maywrite.js

Static analysis: is a script provably read-only? Runs `shparse` (from `$SHPARSE` or `PATH`) with `-r both` to get a JSON AST, then walks it.

    node tools/maywrite.js [-c SCRIPT]... [FILE]...
    node tools/maywrite.js          # reads {"command":...} JSON lines from stdin

Output: one JSON line per input:
    {"call":1,"verdict":"read-only"|"may-write","writes":[{"line", "column", "what", "why"}]}

Exit: 0 all read-only, 1 some may-write, 2 error. Parse errors and unknown constructs are `may-write`.

Uses `tools/maywrite/analyze.js` (tree walk) and `tools/maywrite/commands.js` (command classification and by-argument checks). `verifyAllBuiltinsClassified(mapPath)` reads `src/builtin/builtins.map` and fails if any builtin is unclassified.

Corpus verification: `scripts/verify-maywrite-corpus.sh` runs every repo script judged `read-only` under both bash and `dryrun.js` in a temp directory, asserting no files are created/modified.

## JSON tree

The top is an array of nodes. A node is `{ kind, ...fields }`; lists are arrays, `word` is a chain of parts.

| kind | fields |
|---|---|
| simple_command | bgnd, vars, args, rdir |
| pipeline | bgnd, cmds |
| and, or, arithmetic binary and assignment operators | left, right |
| not, time | cmds (time: posix) |
| list, subshell, brace_group | cmds, rdir |
| for_clause | varn, has_in, args, cmds, rdir, loc |
| case_clause / case_item | word, list / pats, cmds, fallthru |
| if_clause | test, cmd0 (then), cmd1 (else or elif), rdir |
| while_clause, until_clause | test, cmds, rdir |
| function_definition | name, body, loc |
| word, assignment | list |
| redirect | flag (number), fdes, word, delim |
| string | flag (hex string), stra, loc |
| parameter_expansion | flag, name, word, numb, loc |
| command_substitution / arithmetic_expansion | flag, list / tree |
| number, paren_expr, conditional_expr, unary operators | num base / tree / cond ontrue onfalse / node |
| comment | stra, loc (only with shparse -C) |

- loc is "file:line:col"; range is [start, end] byte offsets (shparse -r both; -b needs it).
- string flag: 0x1 double-quoted, 0x2 single-quoted; 0x8000 escaped, 0x10000 glob, 0x80000 here-document body.
  All names: S_TABLE, S_SPECIAL, S_VAR, S_BITS in shast-lib.js; source ../src/expand.h.
- redirect flag: 1 in, 2 out, 4 open, 8 dup, 16 here, 32 strip, 64 append, 128 clobber, 0x200 here-string
  (../src/redir.h).
- command_substitution flag 0x200000 is `<(`, 0x400000 is `>(`; -b rejects these, here-strings and `+=`.

## C counterparts (change both sides together)

| JS | C |
|---|---|
| ast/binary.js KINDS, NODE_NAMES (order) | enum kind in ../src/tree.h, ast_names[] in ../src/ast/ast_names.c |
| ast/binary.js SCHEMA, F_* bits, MAGIC | ../src/tree_ser.h, ../src/tree/tree_serialize.c, tree_deserialize.c |
| JSON field names | ../src/ast/ast_node.c (writer), ../src/ast.h |
| ast/printer.js | ../src/tree/tree_cat.c |

`shast.js -b` must stay byte-identical to `shparse -S`. Format: ../doc/binary-ast.md, manual: ../doc/man/shast.pod.

## Verify

    cmake --build build/x86_64-linux-gnu        # needs BUILD_BINARY_AST=ON BUILD_SHPARSE=ON
    cd build/x86_64-linux-gnu && ctest -R 'binary-ast|shparse-ext|trace2seq'
    echo 'echo "$x"' | SHPARSE=build/x86_64-linux-gnu/shparse qjsm tools/shast.js -d -

A new .js file also goes into the INSTALL_TOOLS list in ../CMakeLists.txt.
