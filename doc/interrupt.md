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
2. `exec_command.c` gives a builtin that was running when the flag got set the status 130; the flag stays set.
3. The builtin returns early when its poll says stop. Poll points: `filter_drain()` and `fd_filter_op()`
   (every filter and chain), `wc`, `vmstat`. `sleep` returns 130 when `sleep()` ends early.
4. `eval_interrupt_poll()` runs before every command of a list and every iteration of `for`, `while` and
   `until`. It takes the flag and unwinds to the prompt (`sh_loop()`'s frame), status 130, through functions
   and subshells. `sh_loop()` also clears a flag left over from the prompt before each list.
5. A foreground external child killed by `SIGINT` (`job_signal()`) raises the flag too, so the list ends
   as it does after a builtin. Not inside a subshell or `$( )`.

A new loop polls like this:

```c
while(!sh_interrupt_poll() && step(ctx, &unit, &len)) { ... }
```

`( )` does not fork, so `sh_siginterrupt()` re-arms INT there: a terminal Ctrl-C (`si_code == SI_KERNEL`)
interrupts, a `kill -INT` from a process still kills the shell. Not yet done for `$( )`: a Ctrl-C inside
one kills an interactive shell. See `TODO.md`, "Interrupt handler for builtins".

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
