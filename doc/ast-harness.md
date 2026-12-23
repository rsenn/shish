# AST harness

For the harness mode (`--harness`, a hook on command resolution and a control socket) see
[Harness mode](#harness-mode) below; it comes with the same build option.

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
supported") until allowlist mode exists. `harness_eval` (the WASI reactor, see `doc/wasm.md`) applies the same
scan and runs the neutralised script. Both share `harness_json()`. Tests: `tests/shutil.js`.

## Harness mode

`shish --harness SETUP [--control SOCKET] ...` (POSIX systems, `BUILD_AST_HARNESS=ON`; these come first).

`SETUP` runs before the script. The functions it defines belong to the harness: the script cannot see,
call, unset or redefine them. Its variables, aliases and traps are the shell's; make what must not change
`readonly`.

### The hook

A function `command_resolve` is called for every command as `command_resolve NAME ARG...`:

```sh
command_resolve() {
  case $1 in
    rm) echo "rm: not allowed" >&2; return 126 ;;   # handled: status 126
    type) echo "$2 is /usr/bin/$2" ;;               # handled: a made-up answer
    greet) REPLY=my_greet ;;                        # a harness function as a "builtin"
    *) REPLY=$1 ;;                                  # run it as usual
  esac
}
```

- `REPLY=name` runs `name` with the same arguments where the script stands, so `cd`, `return`, `set` and
  the others work. A harness function is run for `name` only if it differs from the command's own name.
- Without `REPLY` the command is handled, its status is the hook's.
- While the hook runs it sees harness functions only, and its own commands do not call it again.
- `command`, `exec`, `env`, `xargs`, `find -exec` and pipelines go through the hook too.

The hook shapes what a cooperative script sees. It is not a sandbox: redirections open files without a
command, a program the hook lets through does what it likes, and `IFS` and `PATH` are the script's.

### The control socket

With `--control SOCKET` the shell binds a non-blocking socket at startup, removed when the shell exits. It
does not wait: it tries `accept()` at startup and after every top-level command (an empty line too), never
inside functions, sourced files or while a program runs. A controller that is waiting then gets the prompt
`harness> ` and the shell stands still (the connection blocks) until the controller sends an empty message or
disconnects; the script goes on and a later controller can connect again. A message is its lines up to an
empty line, answered by `ok` or `error` (the last command's status) and the prompt. The shell runs it as
ordinary commands, output going to the controller, but only with these builtins and the functions the
prompt defined: `alias break command dump eval exit export hash help local readonly return`, `set -o`,
`shift trap true type ulimit umask unset`. Anything else (programs, other builtins, the script's own
functions) is refused with status 126; a syntax error runs nothing.

Messages are applied between two top-level commands, so assignments always reach the script's own scope.

### File access: `trap 'handler' IO`

`trap 'handler' IO` runs before every open of a user's file the shell does itself (redirections and builtins such as
`cp`, `touch`, `tar`; not programs). `$1 $2 $3` are `open PATH MODE`, MODE being `r`, `w` or `rw`, plus `a` for
append. A nonzero status denies the open (`Permission denied`, the file is not created); the handler's own
commands are not trapped. While the harness runs, each open the trap saw is queued as
`event open PATH MODE allow|deny` and sent when the next controller connects, before its prompt (65536 bytes at
most, then `event dropped N`).
