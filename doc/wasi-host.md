# wasi-host.js: requirements, design and tasks

One browser WASI host (`web/wasi-host.js`, ESM, no DOM) for three consumers: the shish web demo, the QuickJS
REPL demo and the AI harness. Agreed 2026-12-09 between the shish, quickjs and AI harness sessions.
Status: **host core built** (task 1; decisions of 2026-12-09 below), terminal build flavour not started. Summary: `doc/wasm.md` "Common host design"; task list:
`TODO.md` section 22. Notation below: **[decided]**, **[open]**, **[built]**.

**Decisions 2026-12-09** (chosen from four independent implementations: qwen's was kept, 16 headless tests
under `bun test tests/wasi-host.test.js`):

- clock-only `poll_oneoff` returns 1 event (the expired clock), as 7.5.2 says;
- echo emits a logical `\n` and `OPOST` renders `\r\n` (so echo of a newline is one `\r\n`, never `\r\r\n`);
- a blocking `fd_read(0)` with no data and the interrupt flag pending returns 27 EINTR and leaves the flag set;
- `rename(a, a)` succeeds as a no-op; `O_CREAT` through a dangling final symlink gives ENOENT;
- `tcsetattr(FLUSH)` drops host-queued input only, not bytes already in the ring;
- `createVfs()` always creates `/tmp`, `/dev/null` (discards writes, reads as EOF), `/dev/zero` and `/dev/urandom`
  (a read returns at most 64 KiB);
- one tty per host, shared by all `tty:true` instances, each instance with its own fd table.

## 1. Requirements

### 1.1 Common

- **Owner** [decided]: shish repo, `web/wasi-host.js` is the single source. quickjs and the AI harness keep a copy,
  synced by a POSIX sh script, plus a check test that byte-diffs the copy against `../shish/web/wasi-host.js`.
  No npm package, no submodule, no cross-repo import. [open] final owner call (separate repo?): the user.
- Hand-written ESM, no DOM, no build step, no run-time npm dependency, no line limit (lifted 2026-12-09), implements only
  the imports the modules use. No Emscripten glue, no xterm-pty. No shish- or QuickJS-specific code outside
  the `wasi_tty` and `extraImports` seams.
- The default `shish.wasm` / `qjs.wasm` keep "preview1 only" and run on wasmtime, Node and Wasmer. A separate
  flavour (`-DWASI_TTY=ON`: `shish-web.wasm`, `qjs-web.wasm`) adds the `wasi_tty` imports (a wasm import cannot
  be optional).

### 1.2 Per consumer

| Consumer | Needs from the host | Own work |
|---|---|---|
| shish | line editor (emacs/vi, history, Tab), `read`, `cat` with no file, `trap`, `sleep`, Ctrl-C/Ctrl-D, resize, writable VFS, `cd` (needs a preopen) | `src/wasi/wasi_tty.c` (libc wrappers), `-DWASI_TTY=ON`, `term_escape` parses the resize report, `src/eval/` and `sleep`/`yes` poll `interrupted()` |
| quickjs | the real `repl.js` on a tty (colour, cursor, raw mode), `poll()` with a timer, exact EOF | `-DWASI_TTY=ON`; `os.ttyGetWinSize` falls back to `COLUMNS`/`LINES` and `repl.js` parses the resize report; `JS_SetInterruptHandler` calls `wasi_tty.interrupted()`; fix the `repl.js` spin at EOF |
| AI harness | `quickjs.wasm` and `shish.wasm` in **one** Worker sharing one VFS, synchronous calls; a terminal for the TUI; streaming stdout/stderr | `harness.host_call(op, in_ptr, in_len, out_ptr, out_cap) -> i32` (JSON in/out) passed as `extraImports`; switch the harness's `wasm-bridge.js` (fds 0-2 only today) to the host |

### 1.3 `wasi_tty` imports [decided]

One module name for all flavours (replaces `shish_tty`, `qjs_tty`). Return value is a WASI errno
(0 ok, 59 `ENOTTY`).

```
wasi_tty.tcgetattr(fd i32, ptr i32) -> errno i32   writes the 48-byte struct; 59 for fd > 2
wasi_tty.tcsetattr(fd i32, action i32, ptr i32) -> errno i32   action 0 NOW, 1 DRAIN, 2 FLUSH
wasi_tty.interrupted() -> i32                      1 and clears the flag when pending, else 0
```

The libc-facing wrapper in each project maps errno > 0 to `-1`/`errno`.

Wire struct (not the C `struct termios`, which has `c_line`: 52 bytes in `wasi_compat.h`); the C shim copies
field by field. Little endian, 48 bytes:

```
offset  size  field
 0      u32   iflag
 4      u32   oflag
 8      u32   cflag
12      u32   lflag
16      u8    cc[32]
```

Linux values:

| iflag | | lflag | | oflag | | cc index | |
|---|---|---|---|---|---|---|---|
| `ICRNL` | 0x100 | `ISIG` | 0x1 | `OPOST` | 0x1 | `VINTR` | 0 |
| `IXON` | 0x400 | `ICANON` | 0x2 | | | `VEOF` | 4 |
| | | `ECHO` | 0x8 | | | `VTIME` | 5 |
| | | `ECHOE` | 0x10 | | | `VMIN` | 6 |
| | | `ECHOK` | 0x20 | | | | |
| | | `ECHONL` | 0x40 | | | | |
| | | `IEXTEN` | 0x8000 | | | | |

### 1.4 Resize and interrupt [decided]

- **Resize** in-band: the host writes `ESC [ 8 ; ROWS ; COLS t` into fd 0 before the first read and on every
  resize. No `ioctl`, no winsize import; it also wakes a blocked read/poll. The consumer parses it (shish:
  `term_escape` into `term_size`; quickjs: `repl.js` / terminal lib, with `COLUMNS`/`LINES` as the fallback).
- **Interrupt**: the main thread pushes every byte into the input ring. If the Worker is not in `Atomics.wait`
  (the `waiting` word, set by the host around each wait) and the byte is `0x03`, it also sets the `interrupt`
  word. With `ISIG` set (cooked mode) the host turns `0x03` into the flag and drops the byte, like a tty.
  `wasi_tty.interrupted()` reads and clears the flag.
  Poll sites: shish at command and loop boundaries in `src/eval/` plus `sleep`/`yes` [open: exact places];
  quickjs in `JS_SetInterruptHandler` (called about every 10k opcodes; throws the uncatchable interrupt
  exception).

### 1.5 Host API [decided, object shape still in flux]

```js
import { createVfs, createHost } from './wasi-host.js';

const vfs  = createVfs({ '/home/user': {}, '/tmp': {} });         // shared tree
const host = createHost({ vfs, input, onStdout, onStderr });       // one tty, one fd table per instance

const sh = await host.spawn(shishBytes, { args: ['shish'], env: { HOME: '/home/user' }, tty: true });
const js = await host.spawn(qjsBytes,   { args: ['qjs', 'repl.js'], extraImports: { harness } });

sh.start();                       // runs _start, returns the exit code (reactor: sh.initialize(), sh.exports.*)
host.tty.resize(24, 80);  host.tty.interrupt();
vfs.readFile(p); vfs.writeFile(p, data); vfs.readdir(p); vfs.stat(p); vfs.mkdir(p); vfs.unlink(p); vfs.rename(a, b);
```

| Piece | Rule |
|---|---|
| `input` | `{read(max, timeoutMs), ready(timeoutMs)}`, both blocking. `read` returns `null` = EOF (closed), empty `Uint8Array` = timeout, else bytes. `ready` is also true at EOF (a read would not block). The Worker passes the SAB ring; a test passes a scripted array, no Worker |
| `spawn` | one fd table per instance over the one `vfs`; only the `tty: true` instance gets fd 0-2 as a terminal; `extraImports` adds import groups (`harness`); a build declares only the groups it uses |
| non-tty instance | stdin is empty (read returns 0 bytes = EOF); `start()` handles `proc_exit` itself and returns the exit code, it never throws to the caller |
| instances | the host is instance-agnostic: one wasm per Worker (the two demos) or two in one Worker (harness + shell, synchronous `host_call`) |
| not in the host | `fetch`/network and the LLM transport: page level, through the ring (the harness's `JS-API.md` 8.6) |
| output | `onStdout`/`onStderr` callbacks (streaming); on the page they write to the output ring |

### 1.6 SAB rings [decided layout, fixed for real in task 3]

Input ring, main thread writes, Worker reads. Header `Int32Array`:

| Index | Word | Written by |
|---|---|---|
| 0 | head (write position / change counter, the `Atomics.wait` address) | main |
| 1 | tail (read position) | Worker |
| 2 | waiting (1 while the Worker is in `Atomics.wait`) | Worker |
| 3 | interrupt | main (and the host on `0x03` with `ISIG`) |
| 4 | cols (informational) | main |
| 5 | rows (informational) | main |
| 6 | closed (EOF) | main |

followed by a 64 KiB byte ring (power of two). A second ring of the same shape carries output
(Worker to main). `Atomics.wait`/`Atomics.notify` only; no asyncify. The page must be cross-origin isolated
(COOP/COEP); GitHub Pages cannot set headers, so a `coi-serviceworker` shim is used, and the page stops with a
message when `crossOriginIsolated` is false. A no-SAB fallback is not planned (quickjs keeps its Emscripten
line-eval page, which is not host business).

## 2. WASI imports and VFS

### 2.1 Imports to implement

The `shish.wasm` built in `build/wasi` imports these 29 functions of `wasi_snapshot_preview1` (checked with
`wasm-objdump`, 2026-12-09; the older "28" in `doc/wasm.md` is one short):

```
args_get args_sizes_get environ_get environ_sizes_get clock_time_get proc_exit poll_oneoff
fd_close fd_fdstat_get fd_fdstat_set_flags fd_filestat_get fd_filestat_set_size fd_pread fd_prestat_dir_name
fd_prestat_get fd_read fd_readdir fd_seek fd_write
path_create_directory path_filestat_get path_filestat_set_times path_link path_open path_readlink
path_remove_directory path_rename path_symlink path_unlink_file
```

`random_get` is not imported by shish; the AI harness and quickjs may need it [open: list the `qjs.wasm` imports].
The host implements the union of what the three modules import, nothing more. Unsupported ones return
`ENOSYS` (52) rather than trap.

### 2.2 Semantics

| Topic | Rule |
|---|---|
| tree | in memory, in the host; nodes: file (bytes), directory (map), symlink (target) |
| preopen | one, `/` (`fd_prestat_get` returns it as fd 3); `cd` and relative paths resolve against it |
| environ | `HOME`, `PWD`, `COLUMNS`, `LINES` through `environ_get`, plus what `spawn({env})` gives |
| fd 0-2 | `fd_fdstat_get` filetype 2 (character device); `fd_filestat_get` returns one common `dev` for all three (shish's `term_init` compares `dev`); fd 0-2 are a terminal only for the `tty: true` instance |
| `poll_oneoff` | one call may mix an fd 0 read subscription and a clock timeout; both outcomes are reported correctly (qjs `poll()` with a timer, shish `select()`); clock-only subscriptions sleep in `Atomics.wait` (also for non-tty instances: `sleep`) |
| `clock_time_get` | realtime and monotonic clocks; monotonic never goes backwards |
| `proc_exit` | handled inside `start()`; the exit code is its return value |
| persistence | **built 2026-12-09**: `vfs.snapshot()`/`restore()`/`rev()`, `createHost({onPersist})` (called when the guest waits for input and on exit, if the tree changed), `web/wasi-host-idb.js` `idbStore(name)` on the main thread (the Worker only posts snapshots). Whole-tree snapshots, last writer wins across tabs. OPFS not used |
| Shell API mapping | the harness's `fs.read/write/list/mount` map onto `vfs.readFile/writeFile/readdir/...`; `mount` is not designed [open: the AI harness] |

## 3. Line discipline (host side)

About 100 lines of JS, driven by the termios the program sets through `wasi_tty.tcsetattr`. xterm.js only
delivers raw keys, so a program in cooked mode (shish `read`, `cat` with no file, the QuickJS REPL before raw
mode) needs the host to do the work.

| Flag | Behaviour |
|---|---|
| `ICANON` set | buffer input until newline; backspace (erase) and Ctrl-U (kill line) edit the buffer; Ctrl-D on an empty line is EOF (read returns 0 bytes); `read` returns one line |
| `ICANON` clear (raw) | bytes pass through untouched; `VMIN`/`VTIME` only in the forms 0/1 (return what is there, or block for one byte); others are stored and returned unchanged |
| `ECHO` | echo input to the output ring; `ECHOE` erases visually on backspace (`\b \b`) |
| `ISIG` | `0x03` (`VINTR`) sets the interrupt flag and is dropped |
| `ICRNL` | `\r` from the terminal becomes `\n` on input |
| `OPOST` | `\n` becomes `\r\n` on output |
| others (`IXON`, `IEXTEN`, `ECHOK`, `ECHONL`, cflag, other `cc[]`) | stored and returned by `tcgetattr`, no effect |

`tcsetattr` with `TCSADRAIN`/`TCSAFLUSH`: the pending input is discarded for `TCSAFLUSH`; drain is a no-op (the
output ring is flushed on every write).

## 4. Test plan

- **Runner**: Bun primary (no Node-only API; `node:wasi` is not needed because the own host replaces it). The
  tests feed a **scripted `input` array** (no Worker, no SAB), so the same file also runs under Node, quickjs's
  second runner. Node 23 needs `--experimental-wasm-exnref` for modules with exception handling; Bun has no such
  flag.
- **Built (task 1)**, all under `bun test`, 79 tests:
  - `tests/wasi-host.test.js` (18): VFS, imports, termios struct, line discipline, `poll_oneoff`, rings in a
    Worker, `path_rename`, the default `/tmp` and `/dev/null`;
  - `tests/wasi-host-shish.test.js` (18): `-c` scripts (redirects, `cd`, `ls`, `mkdir`, `cat`, pipes, here-doc,
    globs, stderr) on `build/wasi/shish.wasm`;
  - `tests/wasi-host-suite.test.js` (43): the repo's `tests/*.sh` that pass on the wasi build under the host.
  The last two skip when `build/wasi/shish.wasm` is missing (`cfg-wasi`).
- `tests/web-tty.js` (task 3): scripted key stream: type, edit, history, Tab, vi mode, `read`, `cat` with no file,
  Ctrl-C, Ctrl-D, resize; compare the screen text. A Worker + `Atomics.wait` variant covers the ring (Bun runs
  Workers).
- **Copy check** (task 1, runs in every repo): `sh` script diffing the repo's copy against
  `../shish/web/wasi-host.js` (byte-exact); fails when different, prints the sync command.
- Browser smoke test via the Chrome tools last: screenshot of the prompt, one command, one resize.

## 5. Tasks and state

shish tasks 1-3 write the first version of the host. Details of the shish tasks: `TODO.md` section 22.

| # | Task | Owner | State |
|---|---|---|---|
| 1 | host core: VFS, the imports of 2.1, `poll_oneoff`, `clock_time_get`, `spawn`/`start`, `input` interface, `tests/wasi-host.js`, copy-check script | shish | **built 2026-12-09** (qwen's candidate, about 1600 lines); copy check and sync: `scripts/wasi-host-sync.sh` |
| 2 | `-DWASI_TTY=ON` flavour, one `dev` for fd 0-2 | shish | **built 2026-12-09** (`cfg-wasi-web`, wrappers inline in `wasi_compat.h`, no `wasi_tty.c`), `dev` done |
| 3 | line discipline, SAB ring layout fixed, `tests/web-tty.js` | shish | **built 2026-12-09**: `tests/wasi-host.test.js` (host) and `tests/web-tty.test.js` (the real shell, screen compared) |
| 4 | `ESC[8;R;Ct` in `term_ansi`, `interrupted()` polled in `src/eval/` and `sleep` | shish | **built 2026-12-09** (`src/eval/eval_interrupt.c`, `term_redraw()`) |
| 5-8 | page (`web/term.html`, `term.js`, `shell-worker.js`), demo content, browser matrix, publish through `rsenn` `sites/shish` | shish | decided, not started |
| q1 | copy of the host + copy-check; `-DWASI_TTY=ON` in `CMakeLists.txt`; `repl.js` EOF fix and resize-report parsing; `JS_SetInterruptHandler` hook; list the imports of `qjs.wasm`; `wasm-objdump` EH form | quickjs | decided, not started |
| p1 | copy of the host + copy-check; `harness.host_call` as `extraImports`; `wasm-bridge.js` switched to the host; two instances in one Worker; `fs.mount` mapping | AI harness | decided (8.6), not started |
| all | EH form per module and minimum browser (`wasm-objdump`; shish's `build/wasi/shish.wasm` has a Tag section, so it uses wasm exception handling, legacy or exnref not yet determined) | each session | open |

## 6. Open questions for the user

1. Keep the host in the shish repo with copies elsewhere, or a separate small repository? (still open)
2. Exception-handling form: which browsers and Bun/Node versions are the minimum (needs `wasm-objdump` per module;
   `qjs.wasm` unchecked)?
3. Persistence (IndexedDB or OPFS) and a no-SharedArrayBuffer fallback: postponed, confirm.
4. `fs.mount` semantics for the AI harness: designed by the AI harness.

## 7. Implementer brief (self-contained)

> Historical: this brief produced the four candidate implementations of 2026-12-09. The decisions at the top of
> this file supersede it where they differ (clock-only poll: 1 event; echo `\n` via `OPOST`; EINTR on a blocking
> tty read; `rename(a, a)` succeeds; `/tmp` and `/dev/null` exist).

Everything needed to write `web/wasi-host.js` and its tests without seeing the shish, quickjs or the AI harness
repositories. Sections 1-6 are the project record; where this section is more exact, **this section wins**.
Items marked **[refinement]** make an agreed rule concrete and still have to be confirmed by the quickjs and
shish sessions.

### 7.1 Deliverables and constraints

- `web/wasi-host.js`: one ES module, no imports, no DOM, no Node-only API (`node:*`, `Buffer`, `process`), no
  build step. Runs in Bun, Node 22+, Chromium, Firefox and Safari (a Worker for the blocking
  parts). Plain JS with JSDoc types, no TypeScript.
- `tests/wasi-host.test.js`: tests per 7.9, written with `bun:test` (`import { test, expect } from 'bun:test'`);
  no real `.wasm` is needed (see "headless" in 7.3).
- Do not implement: network, sockets (`sock_*` return ENOSYS), threads, a DOM terminal, xterm.js glue.
- JS facts that matter: wasm `i64` arguments arrive as `BigInt`; guest memory is `WebAssembly.Memory` and
  its `buffer` is replaced on `memory.grow`, so build a fresh `DataView`/`Uint8Array` on every import call.
  `Atomics.wait` is allowed in Workers only, never on the page's main thread.

### 7.2 Exports

```
createVfs(init?)                       -> Vfs
createHost({vfs, input, onStdout, onStderr, size, bell})  -> Host   size = {rows, cols}, default {rows:24, cols:80}; bell: 7.12
scriptedInput(items)                   -> Input      test helper, see 7.7
ringInput(sab)                         -> Input      Worker side: reads the input ring
ringOutput(sab, bell?)                 -> (bytes: Uint8Array) => boolean Worker side: blocking write to the output ring; false once the reader closed it; .close() is EOF
ringPusher(sab, signal?, bell?)         -> {push(bytes), resize(rows, cols), interrupt(), close()}   main-thread side; an abort of signal is interrupt()
ringDrain(sab, cb)                     -> {stop()}   main-thread side: calls cb(Uint8Array) for new output bytes
```

`Host`: `host.spawn(bytes, opts) -> Promise<Instance>`, `host.tty = {resize(rows, cols), interrupt()}` (same-thread
use and tests; on the page the main thread uses `ringPusher`).

`opts`: `{args: string[], env: object, tty: boolean, signal: AbortSignal, extraImports: {module: {name: fn}}}`;
`signal` aborting is a Ctrl-C while `start()` runs (`doc/interrupt.md`) (shish stops the builtin or command list, status 130); `bytes` is a
`BufferSource`, a `WebAssembly.Module`, or `null` (headless, 7.3).

`Instance`: `{instance, exports, memory, wasi, tty, start(), initialize()}`.
`start()` runs `exports._start` and **returns the exit code** (0 if `_start` returns); `proc_exit(n)` is
implemented by throwing a private `ExitSignal` that `start()` catches (never exposed to the caller); any other
exception propagates. `initialize()` calls `exports._initialize` if present (reactor modules).
`wasi` is the object of `wasi_snapshot_preview1` functions, `tty` the `wasi_tty` object, both directly callable.

### 7.3 spawn

1. Compile the module; read `WebAssembly.Module.imports(module)`.
2. Build the import object: `wasi_snapshot_preview1` (every function of 7.5; any other name the module imports
   from that module is filled with a stub returning 52 ENOSYS), `wasi_tty` (7.6; always present, with `tty:false`
   `tcgetattr`/`tcsetattr` return 59 and `interrupted` returns 0), plus `extraImports`. A name imported from any
   other module and not supplied: throw a clear Error.
3. Instantiate; `memory = instance.exports.memory`. Every import reads/writes through `memory`.
4. One fd table per instance (7.4); two instances created from one `Host` share the one `vfs`.

**Headless** (`bytes: null`): no module is compiled; the instance gets a fresh `WebAssembly.Memory({initial: 2})`
(`inst.memory`) and `inst.wasi.*` / `inst.tty.*` are callable directly, so tests can poke arguments into memory
and call e.g. `inst.wasi.path_open(3, 1, ptr, len, 1, 0n, 0n, 0, out)`. [decided here]

### 7.4 File descriptors

- fd 0, 1, 2: stdio. fd 3: the preopen `/` (directory). New fds take the lowest free number >= 4. A closed fd
  number is reused. Every invalid fd returns 8 EBADF.
- An fd object: `{node, offset, flags, preopenName}`; `rights` are accepted and ignored, but reported (below).
- `fd_fdstat_get(fd, ptr)` writes the 24-byte `fdstat`: `u8 filetype @0`, `u16 flags @2`, `u64 rights_base @8`,
  `u64 rights_inheriting @16`. Stdio: `filetype` 2 (character device), `rights_base` **without** `FD_SEEK` (1<<2)
  and `FD_TELL` (1<<5), because wasi-libc's `isatty()` is true only for a character device lacking those rights
  (check against the wasi-libc source). Everything else: all 30 defined rights bits set (0x3fffffff).
- `fd_filestat_get` for fd 0-2 returns one common `dev` (say 1, ino = fd, `filetype` 2) different from the VFS
  `dev` (say 2). A shell compares `dev` of fd 0/1/2 to decide it has a terminal.
- A non-tty instance has the same fd 0-2 objects; fd 0 reads return 0 bytes (EOF).

### 7.5 WASI imports (module `wasi_snapshot_preview1`)

All return an `errno` (i32) unless noted; 0 = success. Pointers are `u32` offsets into guest memory; `iovec`
= `{u32 buf, u32 len}` (8 bytes); little endian.

Errno values used: 0 SUCCESS, 1 E2BIG, 2 EACCES, 6 EAGAIN, 8 EBADF, 20 EEXIST, 21 EFAULT, 27 EINTR, 28 EINVAL,
29 EIO, 31 EISDIR, 32 ELOOP, 37 ENAMETOOLONG, 44 ENOENT, 48 ENOMEM, 52 ENOSYS, 54 ENOTDIR, 55 ENOTEMPTY,
58 ENOTSUP, 59 ENOTTY, 63 EPERM, 70 ESPIPE, 75 EXDEV.
Filetype: 0 unknown, 2 character device, 3 directory, 4 regular file, 7 symlink.

| Import | Signature | Rule |
|---|---|---|
| `args_sizes_get` | `(argc_ptr, bufsize_ptr)` | count, and total bytes of all args each + NUL |
| `args_get` | `(argv_ptr, buf_ptr)` | write the `u32` pointers into `argv_ptr`, NUL-terminated strings (UTF-8) into `buf_ptr` |
| `environ_sizes_get`, `environ_get` | same shape | strings `KEY=value`; always include `HOME`, `PWD` (`/` if unset), `COLUMNS`, `LINES` (from `size`), then `opts.env` (which wins) |
| `clock_time_get` | `(id u32, precision i64, time_ptr)` | id 0 realtime: `BigInt(Date.now()) * 1000000n`; id 1 monotonic: `BigInt(Math.round(performance.now()*1e6))`, never decreases; ids 2, 3 as 1; other id: 28 |
| `random_get` | `(buf, len)` | `crypto.getRandomValues` in chunks of 65536 |
| `proc_exit` | `(code)` | throw `ExitSignal(code)`, no return |
| `fd_close` | `(fd)` | free the fd; closing 0-3 is allowed but a no-op that returns 0 |
| `fd_fdstat_get` | see 7.4 | |
| `fd_fdstat_set_flags` | `(fd, flags u16)` | store `APPEND` (1) and `NONBLOCK` (4); return 0 |
| `fd_filestat_get` | `(fd, ptr)` | 64-byte `filestat`: `u64 dev @0`, `u64 ino @8`, `u8 filetype @16`, `u64 nlink @24` (1), `u64 size @32`, `u64 atim @40`, `u64 mtim @48`, `u64 ctim @56` (ns) |
| `fd_filestat_set_size` | `(fd, size i64)` | truncate/extend with zeros |
| `fd_prestat_get` | `(fd, ptr)` | fd 3: write `u8 tag @0 = 0` (directory), `u32 name_len @4 = 1`; fd > 3: 8 EBADF (this ends the guest's preopen scan) |
| `fd_prestat_dir_name` | `(fd, path_ptr, len)` | fd 3: the string `/` |
| `fd_read` | `(fd, iovs, iovs_len, nread_ptr)` | fd 0: the line discipline of 7.8 (for a non-tty instance: 0 bytes). File: copy from `offset`, advance it. Directory: 31 EISDIR |
| `fd_pread` | `(fd, iovs, iovs_len, offset i64, nread_ptr)` | like `fd_read`, offset given, fd offset unchanged |
| `fd_write` | `(fd, iovs, iovs_len, nwritten_ptr)` | fd 1/2: gather the bytes, apply `OPOST` (7.8), call `onStdout`/`onStderr`; file: write at `offset` (end with `APPEND`), extend with zeros if past the end, set `mtim` |
| `fd_seek` | `(fd, offset i64, whence u8, newoffset_ptr)` | 0 SET, 1 CUR, 2 END; result below 0: 28; stdio: 70 ESPIPE |
| `fd_readdir` | `(fd, buf, buf_len, cookie i64, bufused_ptr)` | entries in order `.`, `..`, then names sorted; each entry = 24-byte `dirent` (`u64 d_next @0` = cookie of the next entry = index+1, `u64 d_ino @8`, `u32 d_namlen @16`, `u8 d_type @20`) followed by the name bytes; start at entry index `cookie`; copy bytes sequentially, truncating the last entry at `buf_len`; `bufused` = bytes copied (equals `buf_len` means "may be more") |
| `path_open` | `(dirfd, dirflags u32, path, path_len, oflags u16, rights_base i64, rights_inh i64, fdflags u16, fd_ptr)` | resolve per 7.5.1; `oflags`: `CREAT` 1, `DIRECTORY` 2, `EXCL` 4, `TRUNC` 8; `dirflags` bit 0 = follow a final symlink; `CREAT|EXCL` on an existing name: 20; `DIRECTORY` on a file: 54; opening a directory for writing is not checked; `fdflags` stored |
| `path_filestat_get` | `(dirfd, flags u32, path, path_len, ptr)` | flags bit 0 = follow symlinks; writes the filestat above |
| `path_filestat_set_times` | `(dirfd, flags u32, path, len, atim i64, mtim i64, fst_flags u16)` | `fst_flags`: ATIM 1, ATIM_NOW 2, MTIM 4, MTIM_NOW 8 |
| `path_create_directory` | `(dirfd, path, len)` | 20 if exists, 44 if the parent is missing |
| `path_remove_directory` | `(dirfd, path, len)` | 55 if not empty, 54 if not a directory |
| `path_unlink_file` | `(dirfd, path, len)` | file or symlink; 31 if directory |
| `path_rename` | `(old_dirfd, old, old_len, new_dirfd, new, new_len)` | replaces an existing file; replacing a non-empty directory: 55; into itself: 28; `a` onto `a`: 0 no-op |
| `path_symlink` | `(old_path, old_len, dirfd, new_path, new_len)` | create a symlink whose target text is `old_path` |
| `path_readlink` | `(dirfd, path, len, buf, buf_len, bufused_ptr)` | target bytes, truncated to `buf_len`; 28 if not a symlink |
| `path_link` | `(old_fd, old_flags u32, old, old_len, new_fd, new, new_len)` | 63 EPERM (no hard links) |
| `poll_oneoff` | `(in_ptr, out_ptr, nsubs, nevents_ptr)` | see 7.5.2 |

#### 7.5.1 Path resolution

- A path is UTF-8 relative to `dirfd`, which is 3 (the root) or an open directory fd. A leading `/` is treated
  as relative to the root `/` (wasi-libc normally strips it, but accept it).
- Split on `/`, skip empty and `.`; `..` pops, and at the root stays at the root (no escape). The root has no
  parent. Symlinks are followed in every non-final component, and in the final one only when the follow flag is
  set; more than 40 hops: 32 ELOOP. A missing component: 44; a non-directory component: 54.
- Names are compared bytewise, case sensitive. Longest component 255 bytes (37 beyond).

#### 7.5.2 poll_oneoff

`subscription` (48 bytes): `u64 userdata @0`, `u8 tag @8` (0 clock, 1 fd_read, 2 fd_write); union at 16:
clock = `u32 id @16`, `u64 timeout @24` (ns), `u64 precision @32`, `u16 flags @40` (bit 0 = absolute);
fd_read/fd_write = `u32 fd @16`.
`event` (32 bytes): `u64 userdata @0`, `u16 error @8`, `u8 type @10`, `u64 nbytes @16`, `u16 flags @24`.

1. Fixed deadline per clock subscription (relative: now + timeout; absolute: timeout, against its clock id).
2. A subscription is ready at once if: a clock whose deadline has passed; `fd_read`/`fd_write` on a VFS file or
   `fd_write` on fd 1/2; `fd_read` on fd 0 when the line discipline has data or EOF (7.8; a non-tty instance:
   always ready, EOF).
3. If something is ready: write one event per ready subscription, set `*nevents`, return 0 without waiting.
4. Otherwise block until the earliest deadline or until fd 0 becomes readable:
   - fd 0 subscribed (tty instance): `input.ready(msUntilDeadline)`;
   - clocks only: `input.sleep(ms)` if provided, else `Atomics.wait` on a private `SharedArrayBuffer` cell
     (in a non-Worker context, a busy-wait is acceptable only in tests);
   - an interrupt (7.6) arriving during the wait ends it: write no events, `*nevents` = 0, **return 27 EINTR**
     (the guest's `sleep`/`select` sees EINTR and checks `interrupted()`). [refinement]
5. Then redo step 2 and write the events (a mixed fd 0 + clock call can return both events).
Events: `type` = the subscription's tag; `error` 0; `nbytes` = bytes available (fd 0) or remaining (file), else 0.

### 7.6 `wasi_tty` imports (module `wasi_tty`)

```
tcgetattr(fd i32, ptr i32) -> errno     tcsetattr(fd i32, action i32, ptr i32) -> errno     interrupted() -> i32
```

- Wire struct, 48 bytes, little endian: `u32 iflag @0, u32 oflag @4, u32 cflag @8, u32 lflag @12, u8 cc[32] @16`.
- `tcgetattr`: fd 0-2 of a `tty:true` instance: write the current struct, return 0; any other fd or a non-tty
  instance: 59 ENOTTY. `tcsetattr`: same fd rule; store the struct; `action` 0 NOW, 1 DRAIN (no-op), 2 FLUSH
  (also discard unread input and the partial line); any other value: 28.
- **Initial struct** (cooked mode): `iflag` 0x0500 (ICRNL|IXON), `oflag` 0x0005 (OPOST|ONLCR), `cflag` 0x00bf,
  `lflag` 0x803b (ISIG|ICANON|ECHO|ECHOE|ECHOK|IEXTEN), `cc`: all 0 except `cc[0]`=3 (VINTR), `cc[1]`=28,
  `cc[2]`=127 (VERASE), `cc[3]`=21 (VKILL), `cc[4]`=4 (VEOF), `cc[5]`=0 (VTIME), `cc[6]`=1 (VMIN).
- Flag values (Linux): `ISIG` 0x1, `ICANON` 0x2, `ECHO` 0x8, `ECHOE` 0x10, `ECHOK` 0x20, `ECHONL` 0x40,
  `IEXTEN` 0x8000; `ICRNL` 0x100, `IXON` 0x400; `OPOST` 0x1, `ONLCR` 0x4.
- `interrupted()`: returns 1 and clears the interrupt flag if it was set, else 0 (flag = `input.flag.take()` if
  the input provides one, otherwise a private variable).
- **Ctrl-C while the guest is busy** [built 2026-12-09]: `ringPusher.push` raises the flag and does not queue the
  0x03 byte when the Worker is not waiting for keys (like a tty driver with ISIG); a guest clock wait
  (`poll_oneoff`, `sleep`) does not count as waiting for keys, so the push wakes it with EINTR. While the guest
  waits for keys the byte is queued and the line discipline or the editor handles it. A Ctrl-C typed in the
  few instructions between two reads of a raw-mode editor is taken as a signal.
- **Resize report**: the bytes `ESC [ 8 ; ROWS ; COLS t` (decimal). The host queues one for fd 0 before the
  first read (from `size`), and `host.tty.resize(rows, cols)` queues another (and updates `size`). The queue is
  read before the `input`. With `ICANON` set the line discipline swallows a complete report found at the start
  of an input chunk instead of delivering it as text. [refinement]

### 7.7 `input`, the ring and the helpers

`Input` object: required `read(max, timeoutMs) -> Uint8Array | null` and `ready(timeoutMs) -> boolean`;
optional `sleep(ms) -> boolean` (true if cut short by an interrupt) and
`flag = {peek() -> boolean, take() -> boolean, raise()}` (the interrupt flag).
`timeoutMs`: -1 = wait forever, 0 = poll. `read` returns `null` = EOF (closed and drained), an empty
`Uint8Array` = timeout, otherwise 1..max bytes. `ready` is true when `read` would not block, **including at EOF**.

`scriptedInput(items)`: `items` is an array of `string` (UTF-8 bytes delivered at once), `Uint8Array`, or a
`number` (a pause of that many ms: `read` returns an empty array and `ready` is false until it has elapsed;
virtual time is fine). After the last item: EOF. `flag` is a plain variable.

**Ring**, one `SharedArrayBuffer` per ring: bytes 0-31 are a header `Int32Array(8)`, bytes 32..65567 a 65536-byte
data area. Two rings: input (main writes, Worker reads) and output (Worker writes, main reads).

| Word | Input ring | Output ring |
|---|---|---|
| 0 head | main: total bytes written (wraps as int32) | Worker: total bytes written |
| 1 tail | Worker: total bytes read | main: total bytes read |
| 2 waiting | Worker: 1 while inside `Atomics.wait` | unused |
| 3 interrupt | main, or the host | unused |
| 4 cols, 5 rows | main (informational) | unused |
| 6 closed | main: 1 = EOF after the data is drained | Worker: 1 when the instance has exited |
| 7 | reserved | reserved |

Positions are free-running counters: `used = (head - tail) | 0`, data index = `counter & 65535`, free =
65536 - used. **Writer**: copy the bytes into the data area first, then `Atomics.add(head, n)`, then
`Atomics.notify(head)`; the main thread (cannot wait) drops bytes that do not fit, the Worker waits on `tail`
until there is room. **Reader**: if `used == 0` and not closed: `Atomics.store(waiting, 1)`,
`Atomics.wait(head, observedHead, remainingMs)`, `Atomics.store(waiting, 0)`, loop; otherwise copy up to `max`
bytes and `Atomics.add(tail, n)` (and `notify(tail)` for the output ring).
`ringPusher.push(bytes)`: write; then if any byte is `0x03` **and** `waiting == 0`, `Atomics.store(interrupt,
1)` and notify `head`. `resize(rows, cols)`: store words 4, 5 and `push` the report of 7.6.
`interrupt()`: store `interrupt` 1 and notify. `close()`: store `closed` 1 and notify.
`ringInput(sab)`: `read/ready` as above; `sleep(ms)` waits on `head` in a loop until the deadline or `interrupt`
becomes 1 (then returns true); `flag` reads/clears word 3. If the host hands a `0x03` byte to the guest (raw mode)
it also clears the interrupt flag.
`ringDrain(sab, cb)`: read the output ring with `Atomics.waitAsync` on `head` when it exists, else poll every
10 ms; call `cb(bytes)` and advance `tail`.

### 7.8 Line discipline and output

Input path of fd 0 (`fd_read` and `ready`): bytes from the resize queue, then from `input`, are processed one by
one with the current termios (`cc[]` values, not hard-coded ones):

1. `ICRNL`: byte 13 becomes 10.
2. `ISIG` and byte == `cc[VINTR]`: raise the interrupt flag; if `ECHO`, echo `^C\r\n`; discard the partial line
   and unread input; drop the byte.
3. `ICANON` set (cooked):
   - `cc[VERASE]` (127) or 8: remove the last code point of the partial line; with `ECHO` and `ECHOE` echo
     `\b \b` (nothing if the line is empty);
   - `cc[VKILL]` (21): remove the whole partial line, echoing one `\b \b` per code point with `ECHO`/`ECHOE`;
   - `cc[VEOF]` (4): partial line empty: queue an EOF mark (the next `fd_read` returns 0 bytes, once); not empty:
     release the line without it, no newline;
   - byte 10: append it and release the line to the readable queue; with `ECHO` or `ECHONL` echo `\n` (`OPOST` renders `\r\n`);
   - any other byte: append to the partial line; with `ECHO` echo it (a control byte below 0x20 other than
     tab as `^` + (byte + 64)).
4. `ICANON` clear (raw): the byte goes straight to the readable queue; with `ECHO` echo it as above (usually off).

`fd_read` on fd 0: cooked: block until a released line or an EOF mark exists, return at most `max` bytes **of
one line** (the rest stays queued). Raw: by `cc[VMIN]`/`cc[VTIME]`: VMIN >= 1: block for the first byte, then
return what is available (up to `max`); VMIN 0, VTIME 0: return at once, possibly 0 bytes; VMIN 0, VTIME > 0:
wait up to VTIME x 100 ms for a first byte. `input.read` returning `null` sets a sticky EOF: every later read
returns 0 bytes.

Output path (fd 1, fd 2 of a `tty:true` instance, and every echo): if `OPOST` is set in `oflag`, each `\n` is
sent as `\r\n`; then `onStdout(Uint8Array)` for fd 1 and echo, `onStderr` for fd 2. A non-tty instance: bytes
unchanged. Callbacks may be absent (output dropped).

### 7.9 VFS

`createVfs(init)`: `init` maps absolute paths to content: a `string` or `Uint8Array` makes a file, a plain object
a directory whose own keys map names to content, recursively; missing parents are created. Example:
`{'/home/user/a.txt': 'hi', '/tmp': {}, '/etc': {'motd': 'hello'}}`.

`Vfs` methods (paths absolute or root-relative, same resolution as 7.5.1; on failure throw `VfsError`, a
subclass of `Error` with `.errno` (the number from 7.5) and `.code` (`'ENOENT'`, ...)):

```
readFile(p) -> Uint8Array (copy)    writeFile(p, data: string|Uint8Array)    readdir(p) -> string[] (sorted, no . or ..)
stat(p) -> {type: 'file'|'dir'|'symlink', size, mtimeMs, ino}    mkdir(p, {recursive}=false)    unlink(p)    rmdir(p)
rename(a, b)    symlink(target, p)    exists(p) -> boolean
```

`writeFile` creates or truncates; the parent must exist (ENOENT) and be a directory (ENOTDIR). `stat` follows
symlinks. Nodes: file `{data: Uint8Array, size, mtime}` (grow by doubling), directory `Map<name, node>`,
symlink `{target}`. Inode numbers: a counter. File sizes are limited only by memory.

### 7.10 Tests to write (headless instances, `scriptedInput`)

1. Preopen: `fd_prestat_get(3)` gives tag 0, name length 1; `fd_prestat_get(4)` gives 8; `fd_prestat_dir_name(3)` is `/`.
2. `path_open` with `CREAT|TRUNC`, `fd_write` "hello", `fd_close`, then `vfs.readFile('/x')` equals "hello" and
   `path_filestat_get` reports `size` 5, `filetype` 4.
3. `path_open` of a missing file without `CREAT`: 44; `CREAT|EXCL` on an existing one: 20.
4. `path_create_directory`, `path_open` inside it, `fd_readdir` lists `.`, `..`, the file with correct `d_next`
   cookies; a `buf_len` too small gives `bufused == buf_len`.
5. `..` at the root stays at the root; a symlink loop gives 32; `path_readlink` returns the target.
6. `fd_seek` SET/CUR/END and `fd_pread` do not disturb each other; writing past the end zero-fills.
7. `clock_time_get` monotonic twice never decreases; `random_get` fills the buffer.
8. `proc_exit(3)` inside `start()`: needs a module, so test through `inst.wasi.proc_exit` that it throws
   `ExitSignal`, and test `start()` with a tiny module built from bytes (`(module (import "wasi_snapshot_preview1"
   "proc_exit" (func (param i32))) (memory (export "memory") 1) (func (export "_start") (call 0 (i32.const 3))))`
   encoded as a `Uint8Array` literal) returning 3.
9. `tcgetattr` on a tty instance returns the 48-byte initial struct above; on a non-tty instance: 59; after
   `tcsetattr` clearing `ICANON|ECHO`, `tcgetattr` returns the new flags.
10. Cooked line: input `["ab", 127, "c\n"]` (bytes) yields the read `ac\n`, and the echo (captured from
    `onStdout`) is `ab\b \bc\r\n`; `["\x04"]` then EOF: first read returns 0 bytes.
11. `^C`: with `ISIG` input `"\x03"` makes `interrupted()` return 1 once, then 0; in raw mode (`ISIG` cleared)
    the byte `0x03` is delivered to `fd_read` and `interrupted()` stays 0.
12. Resize: `host.tty.resize(30, 100)` in raw mode makes the next `fd_read` return `ESC[8;30;100t`; in cooked mode
    the same call delivers nothing to `fd_read`.
13. `poll_oneoff` with a 50 ms clock and an fd 0 subscription over `scriptedInput([20, "x"])` returns the fd 0
    event (`nbytes` 1) first call and the clock event on a later call; clock only, 30 ms: returns the clock event after
    about 30 ms.
14. Non-tty instance: `fd_read(0)` returns 0 bytes; `start()` of a module that calls `proc_exit(7)` returns 7.
15. Ring: in a Bun `Worker`, `ringPusher.push("hi")` is read by `ringInput.read(16, 1000)` as `hi`; `close()` then
    makes it return `null`; a read with an empty ring and `timeoutMs` 20 returns an empty array.

### 7.11 Prompt for Google Gemini (web chat)

Paste this, then the whole of section 7 of this file:

```
You are implementing one JavaScript file, web/wasi-host.js (an ES module, no dependencies, no DOM) and a bun:test file tests/wasi-host.test.js, exactly as specified below. Everything you need is in
the specification; where it is silent, choose the simplest behaviour that matches POSIX and WASI preview1, add a
one-line "// assumption:" comment, and list your assumptions at the end. Output the two files in full, no
placeholders, no TODOs, then the list of assumptions. Do not change names, signatures, errno values, byte
offsets or the ring layout. Mentally run every test of section 7.10 against your code before answering.
SPECIFICATION:
```

### 7.12 Pipe fds and the bell (host to host, e.g. quickjs.wasm reading a shish-web.wasm in another Worker)

A guest can own more fds than fd 0 to 2 that are rings to another host. They are made after `spawn()` and before
`start()`, and also later (from an import):

```
inst.addPipe({read?, write?}) -> fd      the next free fd, from 4 up
  read   = ringInput(sab)                {read(max, timeoutMs), ready(timeoutMs), available(), close()}
  write  = ringOutput(sab, bell?)        (bytes) => boolean, .close()
createHost({bell})                       bell = Int32Array(new SharedArrayBuffer(4)), one per host
```

| call | on a pipe |
|---|---|
| `fd_read` | blocks for data; null from the ring is EOF (0 bytes); with `NONBLOCK`, no data is `EAGAIN` |
| `fd_write` | blocks while the ring is full; a closed ring is `EPIPE` |
| `fd_close` | closes both ends it holds: the reader of its write end sees EOF, the writer of its read end gets `EPIPE` |
| `fd_fdstat_get` | filetype 0 (unknown) with the stdio rights (no seek): `isatty()` is false |
| `fd_seek`, `fd_pread` | `ESPIPE` |
| `poll_oneoff` | a read subscription is ready when data is queued or the ring is closed (`nbytes` = bytes queued, 0 at EOF); a write subscription is always ready |

The bell is how `poll_oneoff` waits for several rings at once: every writer into a ring this host reads rings the same
bell (`ringOutput(sab, bell)`, `ringPusher(sab, signal, bell)`), and the host waits on the bell value it read before
checking the rings, so a ring written in between wakes it at once. A read end without `opts.bell` is refused. If the
tty input ring is polled together with pipes, its pusher must get the same bell or the wait never ends. Not covered:
a blocking `fd_read` on a pipe is not interrupted by the tty interrupt flag (poll first), a write subscription does
not check free space, and a non-tty guest's fd 0 is still EOF (it cannot be a pipe yet).
