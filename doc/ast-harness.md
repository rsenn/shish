# AST harness

Build with `-DBUILD_AST_HARNESS=ON`. `shish --ast-harness -c SCRIPT` (the flag must come first):

1. parses SCRIPT, runs the default visitor (`rm` + recursive flag on `/` or `/*` is blocked)
2. nothing blocked: runs the script
3. blocked: prints `\x1e{"harness":"confirm","ast":[...],"blocked":[{"command":"rm -rf /","reason":"recursive flag on root"}],"script":"..."}` + newline, flushes,
   reads one line from stdin: `y` runs `script` (blocked commands replaced by `:`), anything else or EOF
   does not run it (note on stderr, exit 1)

`ast` has byte ranges (`range`), no `loc`. C API: `src/harness.h`.
Not covered: commands inside `$(...)`, `eval`, or built by expansion.

`--json-mode` (before `-c`, with `--ast-harness`): no notes of the harness on stderr.
Key order of the line is fixed: `harness, ast, blocked, script`.
Contract test: `SHISH=build/harness-on/shish node tests/ast-harness-contract.js` (needs bwrap).

## Library calls (no process, no stdin)

`shutil_check(src, policy)` (`BUILD_SHUTIL_WASM`) returns the same object without the `\x1e` and newline,
as one string: `{"harness":"confirm",...}` when something was blocked, `{"harness":"ok","ast":[...]}` when not,
0 on a syntax error. `policy` 0 or empty is the built-in rule; any other text is refused (0, "policy not
supported") until allowlist mode exists. `phalanx_run` (the WASI reactor, see `doc/wasm.md`) applies the same
scan and runs the neutralised script. Both share `sh_harness_json()`. Tests: `tests/shutil.js`.
