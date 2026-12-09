# Interrupting builtins (Ctrl-C)

An interactive shish stops a running builtin on Ctrl-C and reports status 130, as if a child had died of
`SIGINT`. The model is QuickJS's `JS_SetInterruptHandler`: long loops poll, a handler decides.

## API (`src/interrupt.h`)

```c
typedef int sh_interrupt_fn(void* opaque);   /* nonzero: stop now */

sh_interrupt_poll()                          /* in a loop: 0 go on, nonzero stop */
void sh_interrupt_set(sh_interrupt_fn* fn, void* opaque);   /* NULL fn: the default handler */
int  sh_interrupt_take(void);                /* returns and clears the flag */
```

- `sh_interrupt_poll()` decrements `sh_interrupt_counter`; every `SH_INTERRUPT_COUNTER_INIT` (1024) calls
  it runs the handler. While the handler answers "stop", every poll asks it again.
- The default handler returns `sh_interrupt_flag`. Under `-DWASI_TTY=ON` it first folds in
  `wasi_tty_interrupted()`.
- `sh_interrupt_catch()` is the `SIGINT` handler: it sets the flag and zeroes the counter, so the next poll
  runs the handler at once.

## Native flow

1. `sh_sigignore()` (interactive shell only) installs `sh_interrupt_catch` for `SIGINT`; `QUIT` and `TERM`
   stay ignored. A signal ignored on entry, or a `trap` on INT, is left alone. Forked children get the
   default back (`sh_sigrestore()`).
2. `exec_command.c` clears the flag before a builtin runs and consumes it afterwards: a `SIGINT` during
   the builtin makes its status 130.
3. The builtin returns early when its poll says stop. Poll points: `filter_drain()` and `fd_filter_op()`
   (every filter and chain), `wc`, `vmstat`. `sleep` returns 130 when `sleep()` ends early.

A new loop polls like this:

```c
while(!sh_interrupt_poll() && step(ctx, &unit, &len)) { ... }
```

Not yet covered: the evaluator does not unwind a command list on a native Ctrl-C, so
`while :; do :; done` still needs `kill`. See `TODO.md`, "Interrupt handler for builtins".

## WASI flavour

The host has no signals. `wasi_tty.interrupted()` returns and clears the host's interrupt flag, raised by
a Ctrl-C key, `host.tty.interrupt()`, `ringPusher(...).interrupt()` or an aborted `AbortSignal`
(`spawn(bytes, {signal})`, `ringPusher(sab, signal)`; see `doc/wasi-host.md`).

- Builtins see it through the default handler, like a native `SIGINT`.
- `eval_interrupt_poll()` (`src/eval/eval_interrupt.c`) asks the handler at every command and loop
  boundary without the counter, then:

| State | Action |
|---|---|
| `trap '...' INT` | the trap runs at the next `trap_run_pending()` |
| `trap '' INT` | dropped |
| interactive, no trap | unwind to the prompt, status 130 |
| script | `exit 130` |
