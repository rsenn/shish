# File-access interception and virtual fds (harness mode, stage 3)

Design of the third stage of the file-access interception for `shish --harness`. Stages 1 and 2 are done; this
document is what stage 3 is to build, what is decided, and what is still open. Nothing here is implemented yet.

Related: `doc/ast-harness.md` (the harness, its control socket and prompt), `TODO.md` ("In design: file-access
interception").

## 1. What exists (stages 1 and 2)

- **Stage 1.** Every in-process open of a user's file goes through `open_file(path, flags, mode)`
  (`lib/open/open_file.c`). `open_hook`, when set, takes the call over. Still direct, on purpose: `/dev/tty`,
  `/dev/null`, `/dev/urandom`, the trace log, `/proc/self/maps`, the cwd handle of `tar`, and `.` (`sh_source`).
- **Stage 2.** `trap 'handler' IO` installs `open_hook`. Before each open the handler runs with
  `$1 $2 $3` = `open PATH MODE` (MODE: `r`, `w`, `rw`, plus `a` for append). A nonzero status denies the open
  (`EACCES`). The handler filters by path itself (`case $2 in *.log) ...`). In harness mode each open the trap saw is
  queued as `event open PATH MODE allow|deny` and sent when the next controller connects, before its prompt (64 KB
  at most, then `event dropped N`).

What stage 2 cannot do: change *what* an open returns. It can only allow the real open or refuse it. Stage 3 adds
the third answer: "the open succeeds, but the descriptor is not the file".

## 2. Goal

Every open of a path that matches a rule, whoever in the shell asks (a redirection, `sed -i`, `cp`, `mv`, `awk`,
`touch`, `tar`, ...), yields a descriptor that is a virtual device in the shell's fdtable. The device has one of
three backends, traces what is done with it, and runs filter functions that may log, allow, deny, rewrite or
fabricate data. Think of a virtual inotify that can also stand in for the file.

Scope (decided): only I/O the shell does itself. A program started by the shell (`gzip x.log`) opens files in the
kernel and is not seen. `ptrace` or `LD_PRELOAD` would be a different project.

## 3. Decisions already taken

| Topic | Decision |
|---|---|
| Scope | shish's own I/O only |
| Where it is configured | the harness prompt only (the script cannot change or see rules) |
| Entry points | `trap 'script' IO` (done) and a prompt builtin `intercept PATTERN [r\|w\|rw] FD` |
| Backends | the real file, a simulation, a sinkhole (`/dev/null` drain) |
| Observability | open/read/write/seek/close are traced; logging and filter functions |
| Events while no controller is connected | queued, sent at the next prompt |
| Pattern match | on the path as given, not resolved |
| Functions defined at the prompt | the harness's own list; the script cannot see them |
| Persistence | variables, `set -o` and rules persist for the script; persistent redirects are not needed |

## 4. Concepts

- **Rule.** `PATTERN MODE` plus an action. PATTERN is a shell glob matched with `path_fnmatch` against the path
  as given (`*.log`, `/etc/*`, `out/*.txt`). MODE is `r`, `w`, `rw` (open for reading, writing, either). A rule
  fires when an open's access mode intersects the rule's mode.
- **Device.** A fdtable entry that is not backed by a kernel descriptor (or by one the shell chose, see the
  backends). It owns a small state record: the path as given, flags, position, byte counters, the backend, the
  filter function names.
- **Backend.** What happens to the data: `real`, `sim`, `sink`.
- **Event.** A line the shell queues: `event OP PATH ARGS... RESULT`.
- **Filter function.** A shell function defined at the prompt (so a harness function) that is called per event and
  decides.

## 5. Prompt syntax

```sh
intercept PATTERN [r|w|rw] [-b real|sim|sink] [-f FUNCTION] [-l] [FD]
intercept -d PATTERN [r|w|rw]      # remove one rule
intercept -l                       # list rules, reusable as input
intercept -c                       # clear all rules
```

- `FD` (optional) is the descriptor number the device is installed on in the fdtable when the open happens
  without a requested number (redirections choose their own number). `intercept '*.log' w 18` is the form from the
  original idea: every write-open of a `*.log` file yields fd 18.
  Open question: what happens when 18 is already in use (see 11).
- `-b` selects the backend (default `real`).
- `-f FUNCTION` names the filter function (see 8). Without it the rule only traces.
- `-l` logs every event to the queue even without a filter (default for a traced rule).
- `intercept` must be on the allowed list of the prompt (`harness_allowed.c`) and is built only with
  `HARNESS_MODE`. It is a regular builtin that touches harness state only.
- Order: the first rule added that matches wins, except that a rule with more literal characters in the pattern
  beats one with fewer (the same scoring `exec_map_apply` uses). Re-adding the same `PATTERN MODE` replaces it.

`trap 'script' IO` stays as the lightweight form: it is the filter function for *all* opens, with no backend.
When both exist, the trap runs first (it may deny), then the rules.

## 6. Backends

### real
The real file is opened (through the original `open()`), the device wraps the kernel descriptor, and read/write/seek
go through unchanged, each one traced. This is the default and costs a hook per operation only.

### sink
No file is touched. Reads return end-of-file at once; writes are accepted and discarded (bytes counted); seek
succeeds and moves a virtual position; close frees the record. No kernel descriptor exists. Useful to drain output
the script writes (`> debug.log`) while the controller still gets the events.

A rule may also choose `-b sink -t PATH`, a *drain target*: the data goes to `PATH` (or `/dev/null`, the default)
through the real open, so "sinkhole" and "redirect to another file" share one mechanism.

### sim
The data comes from and goes to a function. Reads call the filter function with `read N` and use what it prints
(its stdout) as the data; writes call it with `write N` and the bytes on its stdin. The function answers an
`EOF`-style status when the simulated file ends. Position is virtual. This lets a controller fabricate a file's
content or validate what the script writes without a file existing.

The three share the device record and the tracing; only the read/write/seek/close operations differ.

## 7. The virtual descriptor in the fdtable

Facts about the code this design builds on (verify before coding):

- A shell fd is a `struct fd` (`src/fd.h`): virtual number `n`, effective kernel number `e`, mode bits, the
  read/write `buffer` pair `rb`/`wb` and the pointers `r`/`w` that builtins use. Buffers take an operation
  `op(fd, buf, len, arg)` (compare `fd_write` in `src/fd/fd_write.c`).
- `fdtable[n]` is the current entry for descriptor `n`; entries chain through `parent`. A redirection pushes an
  entry (`fd_push`), pops it afterwards.
- `fdtable_open_impl` performs a pending open lazily and calls `open_file`.

Plan for the device:

1. New mode bit `FD_VIRTUAL`. A device entry has `e = -1` (or the kernel fd of the `real` backend) and a pointer to
   its record in `->arg` (a field to add, or a side table indexed by `n`).
2. `open_file` cannot return a virtual device (it returns an `int`). So the rules are applied one level up, where
   the entry exists: in `fdtable_open_impl` and in the builtins' open wrappers. Concretely `open_file` gains a
   sibling `open_virtual(path, flags, mode, struct fd** out)`; callers that can handle a device (the fdtable and
   the `open_read`-style lib wrappers) use it, the rest keep `open_file` and get the `real` backend through a
   private kernel descriptor.
3. For builtins that read and write through `int fd` (the lib `open_*` wrappers return a bare integer), the device
   is exposed as a real kernel descriptor: a socketpair or a pipe end whose other end the shell services between
   operations (a tiny single-threaded pump run from the buffer ops). This is the part that makes `sed -i` and `cp`
   work against a virtual file without changing every builtin. Cost: one extra kernel fd per virtual open.
   (Alternative: change those builtins to use `struct fd` buffers. Much larger; not planned.)
4. `fd_close` on a device calls the backend's close, emits `close`, frees the record, closes the pump end.
5. `dup`, `exec N>&18`, `<&18` inside the shell treat the device like any fd: the entry is shared and
   reference-counted by the existing `->dup` mechanism.
6. Forking (`( ... )`, pipelines, `&`) inherits the device: the pump fd is `CLOEXEC`-free only inside the shell's
   own forks; an *exec'd* program sees the pump end as an ordinary pipe (it reads and writes through it, the
   filter still runs in the parent). Open question 11.

## 8. Events, logging and filter functions

Event lines (queued exactly like stage 2, same 64 KB cap, `event dropped N`):

```
event open  PATH MODE allow|deny|virtual BACKEND
event read  PATH N RESULT              # bytes asked, bytes returned (or -1 ERRNO)
event write PATH N RESULT
event seek  PATH WHENCE OFFSET RESULT
event close PATH READ_BYTES WRITE_BYTES
```

Reads and writes can be very many; per-rule rate control (decided as open question 11): `-l` logs every event,
`-s` summarises (one `close` line with the totals, plus `open`), default is summary.

Filter function: `FUNCTION OP PATH ARGS...`, run at the harness's function list (never visible to the script),
with the same isolation the IO and EXEC traps have (own option state, pending redirections hidden, no re-trap).
Its status decides:

| OP | status 0 | status nonzero |
|---|---|---|
| `open` | proceed (virtual) | deny the open (`EACCES`) |
| `read N` | the real/simulated read proceeds | the read fails (`EIO`) |
| `write N` | proceed | the write fails (`EIO`) |
| `seek` | proceed | `ESPIPE` |
| `close` | (informational) | (ignored) |

A filter may also set `REPLY` (as the command hook does) to rewrite: for `open`, `REPLY=sink` or `REPLY=sim` picks
another backend for this open; for `read`/`write`, a harness variable the function fills with replacement data.
(Exact data-rewrite protocol: open question 11.)

## 9. Queue, controller and the prompt

- Events are queued while no controller is connected and sent when the next one connects, before `harness> `.
- A controller can ask for rules and counters at the prompt: `intercept -l`, and a new `dump` form
  `dump devices` (the existing `dump` builtin is on the allowed list) printing every live device: number, path,
  backend, bytes in/out.
- Rules persist after the socket closes; devices opened under a rule live until closed.
- Nothing is sent while a program runs or a prompt is not open: the shell never blocks on the controller.

## 10. Safety and limits

- Only the harness prompt (or its setup script) configures rules; the script cannot read them (`intercept` is not
  allowed in the script's environment: it is a harness builtin like `command_resolve`).
- A rule that matches the harness's own files must not trap them: the control socket, the harness setup file, and
  anything opened while a handler runs are exempt (the busy flag already does the latter).
- Denying a path that shish needs for itself (`/dev/tty`, the shell's own history) is possible only through rules
  the controller writes; those opens are not routed through `open_file` anyway (stage 1 list).
- Resource limits: at most N devices open at once (default 64), the event queue cap, the pump buffer size.
- Windows/mingw builds: `HARNESS_MODE` is POSIX-only, the pump uses `socketpair`; there is nothing to port.
- Cost when off: with no rule and no IO trap, `open_hook` is null and `open_file` is one test.

## 11. Open questions (answer before coding)

1. **Descriptor already in use.** `intercept '*.log' w 18` while fd 18 is open: refuse the open, take another
   number, or replace? Proposal: refuse the rule's fd request and use the number the caller chose (`FD` is then a
   hint only for opens without one).
2. **The pump (7.3) vs changing builtins.** Is one extra kernel fd per virtual open acceptable? If not, the
   builtins that take an `int` from `open_read`/`open_trunc` must be rewritten to use `struct fd` buffers.
3. **Exec'd programs and virtual descriptors (7.6).** Should a device be closed in children that are exec'd
   (the program then cannot use it), or exposed as a pipe the shell serves?
4. **Read/write event volume.** Default summary; confirm, and whether `-l` should sample (every Nth) instead of
   log everything.
5. **Data rewrite protocol.** How a filter hands back replacement bytes: through its stdout (reads) and stdin
   (writes), or through variables? Stdout/stdin are simpler but need the handler's fds isolated further than the
   stage 2 trick does.
6. **Backend `sim` end of file and errors.** One status code per condition, or a small protocol line on stdout?
7. **Rule scope.** Should a rule be limited to one directory, one command name (`sed` only) or one subshell?
   Proposal: not in stage 3.
8. **Name.** `intercept` or `watch` or `vfs`.

## 12. Implementation steps

Each step builds, passes `ctest`, and is committed separately.

1. **Rule table and builtin** (`src/harness/harness_rule.c`, `src/builtin/builtin_intercept.c`): add, delete, list,
   clear, scoring; allowed at the prompt; no effect yet. Tests: `tests/harness.sh` over the socket.
2. **Rule check in the hook** (`open_hook` installed when a rule or an IO trap exists): matching, events for
   `open`, deny. This subsumes stage 2's hook; `trap IO` becomes one filter among rules.
3. **Device record and `sink` backend** (`src/fd/fd_virtual.c`, `FD_VIRTUAL`): open yields a device, read/write/seek/
   close implemented for `sink`, with the pump for descriptors handed to builtins as ints. Tests: redirections
   and `cp`/`sed -i` into a sinkhole.
4. **`real` backend with tracing**: the wrapper around the kernel descriptor, `read`/`write`/`seek`/`close` events,
   summary vs `-l` logging.
5. **Filter functions** (`-f`): isolation (reuse `trap_invoke`'s fd and option guard), status semantics of the
   table in 8, `REPLY` for backend switch.
6. **`sim` backend**: function-driven reads and writes; end-of-file protocol.
7. **Docs and `dump devices`**: update `doc/ast-harness.md`, this file, `TODO.md`, `ChangeLog`.

## 13. Tests to write

- A rule on `*.log` with `sink`: `echo x > a.log` leaves no file, the event queue shows open/write/close with 2
  bytes, and `cat a.log` afterwards finds nothing.
- The same rule with `real`: the file exists and holds the data; events match the byte counts.
- `cp a.txt b.log` and `sed -i s/a/b/ c.log` against each backend (these use `open_file` through the lib wrappers,
  hence the pump).
- A filter that denies `write` after N bytes (disk-full simulation): the builtin reports `EIO`.
- A `sim` file that serves `printf one\ntwo\n` to `while read`.
- Rules do not leak to the script (`intercept` is "not allowed" there) and survive a prompt disconnect.
- Fork safety: a device used inside `( ... )` and `cmd | cmd`; no descriptor leak (`ls /proc/self/fd` count).
- Overload: 10 000 opens with `-l` produce `event dropped N`, never a blocked shell.
