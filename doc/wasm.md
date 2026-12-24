# shish on WebAssembly

shish compiles to a 184 KB `.wasm` module. That is a whole POSIX-ish
shell — pipelines, functions, parameter expansion, arithmetic,
redirections — running in a browser tab, a serverless worker, or any
WASI runtime, with no process and no container underneath it.

Try it in the [playground](../play.html).

## Emscripten (browser, with JS glue)

```sh
CC=emcc CXX=em++ cmake -S . -B build/emscripten \
  -DCMAKE_TOOLCHAIN_FILE="$(dirname "$(which emcc)")/cmake/Modules/Platform/Emscripten.cmake" \
  -DCMAKE_EXE_LINKER_FLAGS="-s WASM=1 -sEXPORTED_RUNTIME_METHODS=['callMain'] -sINVOKE_RUN=0" \
  -DCMAKE_EXECUTABLE_SUFFIX=".html" -DENABLE_SHARED=OFF -DENABLE_PIC=FALSE
cmake --build build/emscripten -j
```

That produces `build/emscripten/shish.js` and `shish.wasm`. Add
`-DENABLE_ALL_BUILTINS=ON` (see [Builtins](builtins.md)) to also get
`cat`/`mkdir`/`grep`/`sed`/etc. as in-process builtins instead of just the
minimal/default set — this is what the [playground](../play.html) itself
is built with (`build/emscripten-all/`: 184 KB core + 63 KB of extra
builtins = 247 KB); the
[site's `files` config](https://github.com/rsenn/rsenn/blob/main/sites/shish/site.config.js)
copies straight from that directory, so rebuild it there before publishing.
The linker flags above already pass what the glue needs:

```
-sEXPORTED_RUNTIME_METHODS=['callMain'] -sINVOKE_RUN=0
```

so the module loads without running anything, and each script is one
`callMain()`:

```html
<script>
  var Module = {
    print: function (line) { output(line); },
    printErr: function (line) { output(line); },
    onRuntimeInitialized: function () { ready(); },
  };
</script>
<script src="shish.js"></script>
<script>
  function run(script) {
    try {
      Module.callMain(['-c', script]);
    } catch (e) {
      // exit() unwinds the wasm stack by throwing; that is not an error
      if (!(e && e.name === 'ExitStatus')) throw e;
    }
  }
</script>
```

`web/index.html` in the repo is exactly this, in 60 lines.

### What works, and what does not

Everything that does not need a process does. Expansion, arithmetic,
control flow, functions, here-documents, variables, the file-utility
builtins against Emscripten's in-memory filesystem.

What cannot work in the browser is anything that forks: pipelines between
two external commands, background jobs, `$(...)` that runs a program.
There are no processes to fork. Compile the utilities you need in as
[builtins](builtins.md) and they run in-process instead.

## WASI (wasmtime, wasmer, Node, webassembly.sh)

Needs [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) (tested with 34,
`/opt/wasi-sdk`, else the newest `/opt/wasi-sdk-NN`; set `WASI_SDK_PREFIX` otherwise). Plain
`cmake -S . -B build/wasi -DCMAKE_SYSTEM_NAME=WASI` finds it the same way and loads its toolchain file:

```sh
. ./cfg-cmake.sh
cfg-wasi                       # writes build/wasi/, MinSizeRel, all builtins
cmake --build build/wasi -j
```

This produces `build/wasi/shish.wasm`, a `wasm32-wasip1` module: 1.2 MB with every
builtin, including `gzip`, `xz`, `zstd` and the other compressors. Each
compression codec has its own switch (`-DLIBARCHIVE_GZIP`, `_BZIP2`, `_LZ4`,
`_LZMA`, `_ZSTD`, `_LZO`, all `ON`); a codec that is off is not built and its
builtins are not compiled in. With zstd, lz4, lzo and bzip2 off, the module is
585 KB:

```sh
cfg-wasi -DLIBARCHIVE_ZSTD=OFF -DLIBARCHIVE_LZ4=OFF -DLIBARCHIVE_LZO=OFF -DLIBARCHIVE_BZIP2=OFF
```

A configure that is repeated in an existing `build/wasi` can keep a stale
toolchain choice; delete the directory before changing the toolchain. liblzma
is built single-threaded there (`XZ_THREADS=no`), as WASI has no threads or
signal masks. wasi-libc
has no `fork`, `exec`, `wait`, `termios`, `pwd` or `sigaction`, so
`src/wasi/wasi_compat.h` (force-included on this target only) supplies
stubs that fail the way a system without the feature does. The build also
links wasi-libc's `-lwasi-emulated-{signal,getpid,process-clocks,mman}`.

The module imports only `wasi_snapshot_preview1` (28 functions) and exports `_start`
and `memory`. `cfg-wasi` and `cfg-wasix` build with `BUILD_AST_HARNESS=ON`, so
`--ast-harness` works in the module (see [ast-harness.md](ast-harness.md)). A configure in an
old `build/wasi` that was made with another toolchain keeps its system name and
its bundled-library sub-builds: remove everything but `downloads-static` first.

### Runtime requirement: WebAssembly exceptions

`setjmp`/`longjmp` carry subshells, pipelines, functions, `break` and
`return`, and wasi-sdk implements them with WebAssembly exception handling
(the legacy `try`/`delegate`/`throw` opcodes in the current wasi-sdk build; checked with wasm-objdump). The engine
must support it:

```sh
node --experimental-wasm-exnref run.mjs build/wasi/shish.wasm -c 'echo hello'   # Node 23
```

Node 24+, recent wasmtime and browsers that ship `exnref` need no flag.
`wasmer` 7.5.0 rejects the legacy opcodes in its default compilers (singlepass,
cranelift, llvm: `legacy_exceptions feature required for try instruction`); its V8
backend accepts them:

```sh
wasmer run --v8 build/wasi/shish.wasm -- -c 'echo hi; (echo sub); echo a | cat'
```
qjsm built with `-DWASM_BACKEND=wamr` (qjs-modules, WAMR with `WAMR_BUILD_EXCE_HANDLING=1`, always
set there) accepts the legacy opcodes; qjsm's default wasm3 backend fails on `_start` with `unknown memory`.
Whether a given host supports it has to be checked per host: if it does
not, instantiation fails before any shell code runs.

### webassembly.sh

Tested with Chrome 152: run `wapm upload` in the terminal, choose
`shish.wasm` (`build/wasi/shish.wasm`), then `shish -c 'echo hi'`.
Functions, subshells, `break` and pipelines between builtins work there.

Plain `shish` starts, but is not a usable interactive shell: webassembly.sh
gives a WASI program no terminal, and answers every read from standard input
with a browser `prompt()` dialog ("Please enter text for stdin:"), one line
at a time, with no prompt line and no editing. Use `-c` there. An interactive
page needs its own terminal front end (see the roadmap).

### What works on WASI

Everything that does not need another process: expansion, arithmetic,
control flow, functions, here-documents, `$(...)` of builtins, pipelines
between builtins and subshells (they run in-process), redirections, and
the file utilities that are compiled in as builtins.

### What does not

- External commands (`sort`, `/bin/sh`, ...) and background jobs (`&`)
  need `fork`: they print `<cmd>: Function not implemented` and give
  status 1. Compile the utilities you need in as [builtins](builtins.md).
- No job control, no terminal handling (`tcgetattr` reports "not a tty"),
  no `/etc/passwd` (`~user` does not expand), a single anonymous user.
- No working directory to change: `cd` fails, relative paths resolve only
  where the host provides a cwd. `ulimit` reports "not supported".
- Files are visible only through the host's preopened directories.

## shutil: parse, format and check from JS (Emscripten)

`-DBUILD_SHUTIL_WASM=ON -DBUILD_AST_HARNESS=ON` with the Emscripten toolchain builds `shutil.js` + `shutil.wasm`,
a library module (no `main`, no shell state). Exports (`cwrap`; `HEAPU8`, `UTF8ToString` are exported runtime methods):

| Export | Returns | Failure |
|---|---|---|
| `shutil_format(src)` / `shutil_format_n(src, len)` | reformatted script | 0 |
| `shutil_parse_ast(src, loc_mode)` / `_n(src, len, loc_mode)` | AST JSON; `loc_mode` 0 none, 1 loc, 2 range, 3 both | 0 |
| `shutil_check(src, policy)` / `_n(src, len, policy, policy_len)` | gate verdict JSON, see `doc/ast-harness.md` | 0 |
| `shutil_error()` | `{"message","line","column"}` of the last failure, 0 after a success; static, never freed | |
| `shutil_free(p)` | frees any pointer returned above (not `shutil_error`'s) | |

The `_n` forms take a byte length and keep embedded NULs; the others stop at the first NUL. A syntax error
returns 0 and leaves the details in `shutil_error()` (valid until the next `shutil_*` call); the instance stays
usable. Inside backquotes the line is the script's, the column counts from the opening backquote. Nothing touches
the file system. Test: `node tests/shutil.js` (also runs under Bun).

## AI harness reactor (WASI, one instance, many scripts)

`-DBUILD_HARNESS_REACTOR=ON -DBUILD_AST_HARNESS=ON` with `cfg-wasi`'s settings builds `shish-reactor.wasm`: `-mexec-model=reactor`,
export `_initialize`, no `_start`. Same legacy-EH engine requirement as `shish.wasm`. Variables, functions and the cwd
persist between calls. Exports: `harness_eval`, `harness_getenv`, `harness_cwd`, `shutil_error`, `shutil_free`, the
`shutil_*_n` calls above, `malloc`, `free`.

```c
int   harness_eval(const char* script, size_t script_len, const char* policy, size_t policy_len);
char* harness_getenv(const char* name, size_t len);   /* shell variable, malloc'd, 0 if unset */
char* harness_cwd(void);                              /* malloc'd; free both with shutil_free */
```

`harness_eval` checks the script, replaces every blocked command by `:`, runs the result; output goes to fd 1/2.
`exit N` and a syntax error inside `eval` end only the call. Result: the exit status (0..255), or

| Code | Meaning |
|---|---|
| 256 | syntax error, nothing ran; `shutil_error()` has message, line, column |
| 257 | `mode reject` and the gate blocked something, nothing ran |
| 258 | policy this build cannot enforce, nothing ran |

`policy` may hold `mode neutralise` (default) or `mode reject` lines and `#` comments; any other line yields 258.
Known gap: an `EXIT` trap does not run at the end of a call (see `BUGS`). Test: `node tests/harness-reactor.js`
(also Bun); the host must preopen `/tmp` for `cd /tmp`.

## WASIX (wasmer)

[WASIX](https://wasix.org) is WASI plus the POSIX parts WASI lacks: `fork`, `exec`, pipes, signals,
threads and a terminal. `shish` built for it forks for real, so pipelines of external commands, `&` and
`wait` work, and there are no `src/wasi/` stubs for those. It needs `wasixcc` and a `wasmer` to run it.

```sh
~/.cargo/bin/wasixccenv install-executables ~/.local/bin    # once: wasixcc, wasix++, wasixar, ... on PATH
export WASIXCC_WASM_EXCEPTIONS=no                           # fork() exists only in this sysroot; also for --build
. ./cfg-cmake.sh
cfg-wasix                                                   # build/wasix/, all builtins
cmake --build build/wasix -j
wasmer run build/wasix/shish.wasm -- -c 'echo hi | cat; (echo sub) & wait'
```

- `WASIXCC_WASM_EXCEPTIONS=no` makes `wasixcc` run `wasm-opt --asyncify`, which implements `fork` and
  `setjmp`, and drops the `exnref` requirement. It has to be set for `cmake --build` too, not only for configure.
- `cmake/toolchain-wasix.cmake` sets `WASIX` (the system name stays `Linux`). `WASIX` makes the bundled zlib
  build static-only, gives libarchive its own configure branch (`-sRUN_WASM_OPT=no`, because the link-only
  probes declare a made-up prototype and `wasm-opt --asyncify` rejects that module) and force-includes
  `src/wasix/wasix_compat.h` (`setpriority`, `fchdir`, `mknod`; `utmp.h` for `uptime`) that wasix-libc lacks.
- `compress`, `uncompress` and `digest` stay `AUTO` (off) under `-DENABLE_ALL_BUILTINS=ON`; `cfg-wasix`
  turns them on with `-DBUILTIN_COMPRESS=ON -DBUILTIN_UNCOMPRESS=ON -DBUILTIN_DIGEST=ON` (`gzip`, `xz`,
  `md5sum`, ... are their command names).
- Run through `wasmer` 7.5.0: pipelines, subshells, `&`/`wait` (child pid 2), `sha256sum`, `xz` and `gzip`
  round trips work. The `build/wasi` binary does not run there (see BUGS). The interactive prompt is untried.

### The Wasmer package

```sh
scripts/wasmer-package.sh [-p] [-v VERSION] NAMESPACE      # stages build/wasix/wasmer-pkg/, builds shish.webc
wasmer login                                               # once; -p runs `wasmer publish`
wasmer run NAMESPACE/shish -- -c 'echo hi'
```

- The version is `PACKAGE_VERSION` plus `.0`, or `-v`. A published version cannot be changed: a fix to the
  package text is a new version (0.10.0 to 0.10.2 so far).
- The registry resolves the README's relative links against its own site, where they are dead, so the script
  rewrites `doc/NAME.md` to the landing page's `docs/NAME.html` and any other relative link to the file on
  GitHub. The manifest's `homepage` is the landing page.
- The package page's "Executables" tab lists native executables Wasmer compiled from the module; the `.wasm`
  is in the package: `wasmer package download NAMESPACE/shish -o shish.webc`, then `wasmer package unpack
  shish.webc --out-dir out`.
- webassembly.sh cannot run it: that page pulls from wapm.io and runs plain WASI with an old Wasmer-JS.

## Interactive web demo (xterm.js): plan

Goal: a static page with a fully interactive shish: prompt, line editing (emacs and vi mode), history, tab
completion, `read`, `trap`, `sleep`, Ctrl-C and Ctrl-D, a resizable terminal, a writable in-memory file system.
No server, no external commands (there is no `fork`), no job control. Status: **host core built** (`web/wasi-host.js`, 79 Bun tests), `-DWASI_TTY=ON` flavour built (`cfg-wasi-web`) with interrupt and resize, the page is built by the `rsenn` session; the
tasks are in `TODO.md` section 22 ("Web demo"). `web/index.html` today is the Emscripten playground: `-c`
scripts only, no terminal.

### What the line editor needs

`term_init()` (`src/term/term_init.c`) turns the editor on only when all of this holds:

| Condition | In a WASI host today |
|---|---|
| fd 0 and the output are character devices (`FD_CHAR`, from `fstat`) | a host reports this through `fd_fdstat_get` (filetype 2) |
| fd 0, 1, 2 have the same `dev` (`fdtable[i]->dev == input->dev`) | host must return one `dev` in `fd_filestat_get` |
| `tcgetattr(fd 0)` succeeds | **fails**: `wasi_compat.h` returns `ENOTTY` |
| `tcsetattr` works (raw mode while editing, cooked while a command runs) | **fails**, same stub |
| window size (`TIOCGWINSZ`, `SIGWINCH`) | **missing**: no `ioctl`, no signals |
| a blocking read of fd 0 (`select()` in `term_jobwait`, so `poll_oneoff`) | host-specific, see "Blocking" |

Without them shish falls back to plain line input (what webassembly.sh gives, see above).

### Decisions

1. **Emscripten-less: clang to WASI, plus a JS host we write ourselves.** The module is `shish.wasm` built by
   clang (wasi-sdk, `cfg-wasi`); no Emscripten compiler, no `shish.js` glue, no xterm-pty. The host is lean on
   purpose:
   - plain ESM, no DOM, no build step, no npm dependency at run time (xterm.js is the only third-party
     file, and only on the page);
   - no line limit (lifted 2026-12-09, the host is about 1600 lines); it implements only the imports the module really uses (28 today, plus `wasi_tty.*`);
   - the host work is the same one the AI harness needs for `quickjs.wasm` (the harness's `JS-API.md`, 8.6),
     so it carries no shish specifics outside `wasi_tty`.
   Decided 2026-12-09. The Emscripten + xterm-pty route is dropped, not kept as a fallback: if a task below
   grows, it is cut down, not replaced.
2. **A separate build flavour for the terminal imports** (`-DWASI_TTY=ON`, output `shish-web.wasm`). The
   terminal needs imports that plain WASI does not have; a wasm import cannot be optional, so the default
   `shish.wasm` keeps its "preview1 only, 28 imports" property and runs on wasmtime, Node and Wasmer unchanged.
3. **tcgetattr/tcsetattr go to the host** (`wasi_tty.tcgetattr`, `wasi_tty.tcsetattr`, a pointer to a small
   struct: iflag, oflag, cflag, lflag, `cc[]`). The host needs the real flags because it implements the line
   discipline: xterm.js only delivers raw keys, and a program in cooked mode (the `read` builtin, `cat`
   with no file) needs echo, backspace, line buffering and Ctrl-D from the host.
4. **Host line discipline** (about 100 lines of JS), driven by the flags: `ICANON` (buffer until newline,
   backspace, Ctrl-U, Ctrl-D = EOF), `ECHO`, `ISIG` (Ctrl-C raises the interrupt, below), `ICRNL`,
   `OPOST` (`\n` becomes `\r\n` on output). In raw mode (the editor, `ICANON` off) bytes pass through untouched.
5. **Resize in-band**: no `SIGWINCH`, no `ioctl`. The host writes `ESC [ 8 ; ROWS ; COLS t` into fd 0 (the
   xterm window-size report; a terminal never sends it as input, so it cannot collide) before the first
   read and on every resize. `term_escape` parses it into `term_size`; it also wakes a blocked `select`,
   which a plain imported getter could not.
6. **Ctrl-C while a command runs**: the Worker is busy, so the main thread sets a flag in the shared buffer;
   the shell polls it through `wasi_tty.interrupted() -> i32` at command and loop boundaries and takes
   the normal SIGINT path (`trap`, `sh_sigint`). Open: where exactly the poll goes (`src/eval/`), and a
   builtin that loops without commands (`yes`, a long `sleep`) must poll too.
7. **Blocking, no event loop on the page**: the wasm module runs in a Worker; `fd_read` and `poll_oneoff` on
   fd 0 and `clock` block in `Atomics.wait` on a SharedArrayBuffer ring that the main thread (xterm.js
   `onData`) fills. The page must be cross-origin isolated (COOP/COEP): GitHub Pages cannot set headers,
   so a service-worker shim such as `coi-serviceworker` is used; the page says so and stops when
   `crossOriginIsolated` is false. Open: a no-SAB fallback (asyncify or JSPI) is not planned.
8. **File system in the host** (`web/wasi-host.js`, ESM, no DOM, shared with the AI harness): an in-memory tree,
   the WASI file imports (`path_open`, `fd_read/write/seek/readdir`, `path_create_directory`,
   `path_unlink_file`, `path_rename`, `fd_filestat_get`, `path_filestat_get`, `fd_prestat_*`, clock, random),
   one preopen `/`. `cd` needs a preopen to resolve against (the reactor already does `cd /tmp` that way);
   `HOME`, `PWD`, `COLUMNS`, `LINES` come in through `environ`. Persistence is built (2026-12-09):
   the host takes whole-tree snapshots when the guest waits for input and on exit, the page saves them in IndexedDB
   (`web/wasi-host-idb.js`), OPFS is not used.

### Common host design (agreed 2026-12-09 with the quickjs and AI harness sessions)

One `wasi-host.js` serves shish, QuickJS and the AI harness. Status: **host core built 2026-12-09** (picked from four
candidates; decisions in [wasi-host.md](wasi-host.md)); `wasi_tty` build flavour, page, copies in quickjs and the AI harness open.
Full requirements, import list, line discipline, test plan and tasks: [wasi-host.md](wasi-host.md).

- **Owner**: this repo, `web/wasi-host.js`. quickjs and the AI harness keep a copy (POSIX sh sync script) plus a check
  test that diffs it against this file. Final owner call is the user's.
- **One import module `wasi_tty`** for every flavour (not `shish_tty`, `qjs_tty`):

  ```
  wasi_tty.tcgetattr(fd i32, ptr i32) -> errno i32     errno 59 (ENOTTY) for fd > 2
  wasi_tty.tcsetattr(fd i32, action i32, ptr i32) -> errno i32   action 0 NOW, 1 DRAIN, 2 FLUSH
  wasi_tty.interrupted() -> i32                        1 and clears the flag when pending
  ```

- **Wire struct** (not the C `struct termios`, which has `c_line`): little endian, 48 bytes,
  `u32 iflag, oflag, cflag, lflag` at 0..15, `u8 cc[32]` at 16..47; Linux flag values as in
  `src/wasi/wasi_compat.h`. `src/wasi/wasi_tty.c` copies field by field and maps errno > 0 to `-1`/`errno`.
- **Resize** in-band (`ESC [ 8 ; ROWS ; COLS t` into fd 0); no winsize import.
- **Interrupt**: the main thread pushes every byte into the ring; if the Worker is not in `Atomics.wait`
  (`waiting` word) and the byte is `0x03`, it also sets the `interrupt` word. With `ISIG` set the host turns
  `0x03` into the flag and drops the byte.
- **API**: `createVfs(tree)`, `createHost({vfs, input, onStdout, onStderr})`,
  `host.spawn(bytes, {args, env, tty, extraImports})` -> `{start(), initialize(), exports}`,
  `host.tty.resize(rows, cols)`, `host.tty.interrupt()`, `vfs.readFile/writeFile/readdir/stat/mkdir/unlink/rename`.
  Two instances in one Worker share one `vfs`, each with its own fd table; only the `tty: true` one has a
  terminal on fd 0-2.
- **`input`**: `{read(max, timeoutMs), ready(timeoutMs)}`, blocking; `null` = EOF, empty `Uint8Array` =
  timeout, else bytes; `ready(timeoutMs)` is also true at EOF (a read would not block). `poll_oneoff` handles
  an fd 0 read plus a clock timeout in one call, returning both outcomes; clock-only subscriptions sleep in
  `Atomics.wait` (also for non-tty instances); `clock_time_get` monotonic.
- **Non-tty instance**: stdin is empty (read returns 0 bytes = EOF); `start()` handles `proc_exit` itself and
  returns the exit code, it does not throw.
- **Ring** (proposal, fixed in task 3): `Int32Array` header `[0]` head, `[1]` tail, `[2]` waiting, `[3]` interrupt, `[4]` cols, `[5]` rows
  (informational), `[6]` closed (EOF), then a 64 KiB byte ring; a second ring of the same shape carries output. `Atomics.wait`/`notify`.
- **Tests**: Bun is the primary runner; a scripted `input` array needs no Worker, so the same file also runs
  under Node (quickjs's second runner). The copy check is one script that diffs against `../shish/web/wasi-host.js`.

### Page layout

```
 main thread (web/term.js)              Worker (web/shell-worker.js)
 +--------------------------+  SAB    +-----------------------------------+
 | xterm.js + fit addon     |<------->| wasi-host.js: VFS, WASI imports,  |
 | keys -> input ring       |  rings  |   line discipline, tty imports    |
 | output ring -> term.write|         |   +- shish-web.wasm  (_start)     |
 | resize -> CSI 8;r;c t    |         +-----------------------------------+
 +--------------------------+
```

Files, all under `web/`: `term.html`, `term.js`, `shell-worker.js`, `wasi-host.js`. The Pages site is generated
from the `rsenn` repo (`sites/shish`, its `files` list copies from `build/`); the page is published there, not
edited on `gh-pages`.

### Limits to state on the page

No external commands (`sort`, `git` print `Function not implemented`: replace by a clearer message), no
background jobs and no Ctrl-Z, no sockets (only `fetch`, below), nothing persists after a reload. Needs a browser with WebAssembly
exception handling and cross-origin isolation (check Chrome, Firefox, Safari per version; which EH form the
wasi-sdk build emits is checked with `wasm-objdump`, the two sections above disagree).

### fetch, curl, wget, wput (web build only)

One builtin (`src/builtin/extra/builtin_fetch.c`, `-DBUILTIN_FETCH=ON`, only with `-DWASI_TTY=ON`; `cfg-wasi-web` sets
both) moves archives in and out of the sandbox. `curl`, `wget` and `wput` are the same function reading `argv[0]`;
native builds leave it out (they have the real tools).

```sh
fetch https://host/x.tar -o x.tar            # GET (curl: -O names the file from the URL)
wget https://host/x.tar                      # saved as x.tar; -O - writes to stdout
tar -cf - dir | fetch -T - https://host/up   # PUT (curl -T)
curl -d @x.tar -H 'Content-Type: application/x-tar' https://host/upload   # POST
wput x.tar https://host/up/x.tar             # PUT
wget -c https://host/big.tar                 # resume (curl -C -, fetch -r): sends Range: bytes=N-
```

The request is one host import group, `wasi_net`: `start(method, url, headers, body)`, `wait(ms, progress)`, `abort()`,
`read` (response body) and `head` (response headers). The transfer is an `XMLHttpRequest` in a helper worker the host
spawns, so `http://` and `https://` cost no code in the module and progress events arrive while the shell is blocked in
`wait` (Atomics on a SharedArrayBuffer; the body comes back in a growable one). On a terminal `fetch` draws
`dn [#########-----------]  45% 1.2M/2.7M` on stderr (`up` for an upload; `-s`/`-q` turn it off), and Ctrl-C aborts.
Without Worker/SharedArrayBuffer, or with `createHost({fetch})`, the request runs synchronously inside `start` and there
is no bar (`fetch(method, url, [[name, value]...], body|null)` returns `{status, head, body}` or `null`: how Bun and Node
test it).

The tab's CORS rules apply: the server must send `Access-Control-Allow-Origin`, and a POST/PUT with a custom header needs
a preflight answer. `raw.githubusercontent.com` and GitHub Pages send it, so they work for downloads; Pages cannot
receive an upload. A refused request prints `network error or blocked by CORS` (the browser does not say which). The
response is held in memory until it is read, so a big download needs that much twice.

### Test

`node tests/wasi-fetch.mjs` runs `fetch`/`curl`/`wget`/`wput` and `tar` in `shish-web.wasm` against a stub transport.

The host has no DOM, so Bun runs it (Bun is the test runtime, not Node.js; Bun 1.4.2 is installed; the tests may use
`bun:test` or plain scripts, but no Node-only API such as `node:wasi`, which the own host replaces anyway): `tests/web-tty.js` drives `wasi-host.js` with a scripted key stream
(type, edit, history, Tab, `read`, Ctrl-C, resize) and compares the screen text. A browser smoke test through
the Chrome tools (screenshot of the prompt, one command, one resize) comes last.
Bun runs the `Worker` + `Atomics.wait` path too, so the same test covers the SharedArrayBuffer rings. To check first:
whether Bun's JavaScriptCore accepts the module's exception-handling form (`wasm-objdump`; Bun, unlike Node 23, has
no `--experimental-wasm-exnref` flag to fall back on), and the browsers' engines still need their own smoke test.

## Why put a shell in WebAssembly

- **Documentation and tutorials that actually run.** A shell prompt on a
  docs page, doing real work, with no backend to keep alive.
- **Agent UIs.** A browser-side coding assistant can run its shell
  commands in the tab, against a virtual filesystem, without a container
  per session — see [Agent sandboxes](agents.md).
- **Edge and serverless.** A 184 KB module is a plausible unit of
  deployment where a container image is not.
- **Teaching and testing.** The same shell binary in CI, in the
  container, and in the browser means one behaviour to learn.
