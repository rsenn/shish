# Plan: a complete `tar`, and the code the archivers share

Status: **plan, nothing in here is implemented yet.** This file is the *design* (the why and the what);
the bounded tasks (files, test, done condition, dependencies, size gate) are in `TODO.md` section 23a, in
the order they are to be done. A task never needs a later one. Facts about today's code were measured
against `/usr/local/bin/shish` (commit `3acfa9ea`).

Design specification: tar has no POSIX page (POSIX.1-2024 standardises `pax`, see P1). `tar` follows GNU tar
1.35 in options, messages and exit status; where GNU and bsdtar differ, GNU wins. `cpio`, `pax`, `zip` and
`unzip` follow the POSIX page, Info-ZIP and GNU cpio, in that order of availability.

## 0. Where things stand

`src/builtin/filter/builtin_tar.c` (libarchive, `BUILTIN_TAR`) is finished against GNU tar 1.35 (state of 2026-12-17):

| Aspect | Now |
|---|---|
| Operations | `-c -x -t -r -u -d -A --delete`, old style (`tar cvf a.tar d`), positional `-C` |
| Format | `-H v7\|ustar\|oldgnu\|gnu\|pax\|posix`, default gnu; compression `-z -j -J -Z -a -I` and `--lzma --lzip --lzop --lz4 --zstd` |
| Filter chain | reads the archive from the chain or stdin, writes it as step units; `tar -cf - d \| tar -tf -` works |
| Selection | `--exclude` family, wildcard flags, `-T -X -0`, `--no-recursion`, `-N --newer-mtime`, `--transform`, `--strip-components` |
| Extract | `arc_ext` (archive_write_disk): leading `/` stripped, `..` and writes through symlinks refused; `-k -U -p -m -O --occurrence` |
| Create | `-h -P --one-file-system --owner --group --mode --mtime --remove-files -b --totals`; `-r/-u/--delete/-A` rewrite through a temp file |
| Messages / status | GNU wording, status 0/1/2, "Exiting with failure status due to previous errors", `2>file` honoured |
| Tests | `tests/builtin-tar.sh`, the tar block of `tests/fixed.sh`, `tests/archive-compat.sh` (GNU tar both ways) |

Open: `BUGS` (list `-C` lines, `-T` together with operands, pax with non-UTF-8 names, hard links stored as copies) and the documented
omissions in `help_tar` (multi-volume, `-g`, `--to-command`, `--checkpoint`, remote archives, `-W`, `--sparse-version`, `--index-file`,
`--atime-preserve`). The text below is the design as it was when the work started.

## 0.1 Decisions taken (investigation, reviewed with the Opus advisor)

| # | Question | Decision | Evidence |
|---|---|---|---|
| D1 | How does the create side deliver bytes into a chain? | `arc_io.out` (one `alloc()`ed chunk, 64 KiB + one block of slack, `alloc_re()` only when a single header exceeds it, reused for the whole run) is filled by libarchive's write callback and returned as the unit. One copy, the minimum | `filter.h`: `in.sink` is NULL in a chain; `fd_filter_op` adopts the unit as `b->x`, so a stage only ever *returns* a unit. libarchive's push API hands the callback its own block, reused when the callback returns, so a copy is unavoidable |
| D2 | Unit lifetime | `out` is reset at the **start** of the next `step()`, never before returning | the unit must stay valid until the next `step()` (`filter_step_fn`) |
| D3 | End of archive | `archive_write_close` (trailer blocks + compressor flush) is the **last state of the step machine**; `finish()` cannot emit output | `finish` runs after the last `step()` |
| D4 | Operands | `setup()` takes **all** operands off `in.files` (members, files to archive), as grep does with its pattern; otherwise `filter_in_peek` opens `d` as an input file | root cause, with the fd use, of today's broken chain |
| D5 | Matching (A3) | `arc_sel` matches by itself with `path_fnmatch` (`PATH_FNM_PATHNAME` for the slash flags, a component loop for unanchored); `archive_match` is not used for names | `archive_match.c`: exclusion hardcodes `NO_ANCHOR_START\|NO_ANCHOR_END` (no `--anchored`), inclusion always globs (GNU default is verbatim operands), no slash flag, `*` crosses `/`. Pruning is done by not calling `archive_read_disk_descend`, so `set_matching` is not needed either |
| D6 | Task order | T1 is split: **T1 read side** (list/extract, needs A1) and **T2 create side** (needs A2, A5). `arc_sel` is optional (NULL) in `arc_add`, so A5 does not wait for A3 | the plan's own rule "a task never needs a later one" |
| D7 | Default create format | `gnu`, as GNU tar; `--xattrs/--acls/--selinux` force `pax` or error. T11a first checks libarchive's gnutar writer on names > 100 bytes, long link targets, uid > 2097151, non-ASCII names, and that `tests/builtin-tar.sh` does not rely on pax headers | GNU wins in the hierarchy of the header; checked: bsdtar `--format=gnutar` stores a 130-byte name and a long link correctly |
| D8 | "Byte for byte equal to GNU" | **Dropped** as a done condition. Measured: `tar --format=gnu` with `--mtime=@0 --owner=0 --group=0 --numeric-owner` gives 10240 bytes, bsdtar's gnutar 7680 (blocking, padding, header field bytes differ). T15 compares cross-list/cross-extract results and parsed header fields | `cmp` at byte 137 |
| D9 | Zero-copy shared window (`doc/zero-copy-chain.md`) | **Not targeted.** libarchive is push-only with its own reused block, so a window owned downstream buys nothing here. `step()`/`filter_in_peek` is the right level of ambition. If that document is ever implemented, `arc_io.out` is the single place that changes | one cross-reference line in each document |
| D10 | Compression | libarchive filters (`archive_write_add_filter_*`), not a `compress` stage in the chain | `builtin_compress.c` is itself libarchive; a stage would add a buffer copy and a stage for the same bytes |
| D11 | Layer location and API | Confirmed: `src/archive/` + `src/archive.h`, `arc_` prefix, one function per file, `#if HAVE_LIBARCHIVE`, format-agnostic. API grew by three (found by the investigation): `arc_names` (names from `filter_in`), `arc_ext` (an explicit task, it was only in the header sketch), `arc_rewrite` (shared by `tar -r/-u/--delete` and `zip -u/-d`) | see section 1.1 |
| D12 | `tar` also reads the read-only formats | `tar -tf x.7z`, `-tf x.iso`, `-tf x.mtree`, `-xf x.zip` work with no extra code once T1 uses `support_format_all`; O2 only adds the test and a help line, no new builtin | `archive_read_support_format_all` |

## 1. Where the shared code goes

Four archivers come after tar (`cpio`, `zip`/`unzip`, `pax`, `ar`) and they all do the same things: move bytes in
and out of libarchive, select entries, walk the disk into an archive, write an entry to disk, print a listing.
That code is not copied four times and does not go in the wrong layer.

| Layer | Fits? | Why |
|---|---|---|
| `lib/` | no | generic primitives with no shell dependency; the shared code needs `struct filter_in`, `buffer` chains, `sh_interrupt_poll` |
| `text/` | no | text engines (`text/dfa`); an archive is not text |
| `src/builtin/*/builtin_*.c` | not for shared parts | one file is one builtin; copying between them is the thing to avoid |
| **`src/archive/` + `src/archive.h`** | **yes** | same arrangement as `src/filter.h` + `src/filter/`; `file(GLOB LIBSHELL_SOURCES src/*.h src/*/*.c)` picks it up, no CMake change |

Rules: (1) `arc_` prefix, never libarchive's `archive_`. (2) One function per file, each wrapped in
`#if HAVE_LIBARCHIVE`. (3) Format-agnostic only: option tables, format names and mode letters stay in
`src/builtin/filter/builtin_<name>.c`. (4) A function enters the layer in the task that first needs it; a helper
only tar uses stays `static`. (5) The builtins live in `src/builtin/filter/`; `cmake/Builtins.cmake` finds a
source in any tier, so only the tier line and one `git mv` change. (6) Every task reports the `size` delta on
`MinSizeRel`.

### 1.1 The shared API (`src/archive.h`)

```
struct arc_io      one archive stream: libarchive handle + how its bytes move
  arc_io_open_read   (io, filter_in*|fd)      read callback over filter_in_peek/skip, or archive_read_open_fd
  arc_io_open_write  (io, fd|-1, filter)      fd >= 0: archive_write_open_fd; -1: write callback appends to io->out
  arc_io_reset       (io)                     out.len = 0; called at the START of step() (D2)
  arc_io_close       (io)                     archive_write_close = last state of the machine (D3); frees; first error

struct arc_sel     which names take part: own matcher on path_fnmatch (D5)
  arc_sel_add        (sel, pattern, kind, flags)  kind include|exclude; flags anchored, wildcards, slash
  arc_sel_match      (sel, name, is_dir)          -1 excluded, 0 not selected, 1 selected; marks the include as used
  arc_sel_unmatched  (sel, const char** pattern)  iterate includes never used ("Not found in archive")
  arc_sel_newer      (sel, time, which)           -N / --newer-mtime (own compare; no archive_match)

struct arc_names   a list of names read from a filter_in (-T - , cpio -o, zip -@) or a file, newline or NUL delimited
  arc_names_open / arc_names_next (names, const char** p, size_t* n) / arc_names_close

struct arc_add     resumable disk -> archive walk (wraps archive_read_disk, sel optional)
  arc_add_init (add, io, sel|NULL, flags) / arc_add_path (add, root) / arc_add_step (add, budget) / arc_add_free
  states HEADER, DATA, TRAILER; `budget` bytes of file data per call; 1 more, 0 done, <0 error

struct arc_ext     resumable archive -> disk or -> a unit (wraps archive_write_disk)
  arc_ext_init (ext, io, sel|NULL, flags) / arc_ext_step (ext, unit, len) / arc_ext_free
  one header, or one archive_read_data_block per call; flags: keep_old, skip_old, keep_newer, unlink,
  preserve, same_owner, numeric_owner, no_time, to_unit (-O, p), strip

struct arc_rewrite old archive -> temp file -> rename (D11): arc_rewrite_open / _copy_entry / _skip / _finish / _abort
arc_name_xform     (stralloc*, name, flags, strip) strip leading '/', "../", --strip-components; one message per run
arc_list_line      (stralloc*, archive_entry*, style)  "name", GNU -tv, cpio -tv, unzip -l; the style is the caller's
arc_filter_by_opt  (letter|name)  z j J Z / gzip bzip2 xz compress lzma lzip lzop lz4 zstd -> archive_write_add_filter_*
arc_err            (status*, who, name, msg)  "who: name: msg", keeps the worst status (0, 1 differ, 2 fatal)
```

### 1.2 How a step produces output, and why memory stays bounded

`step()` hands back a pointer to a unit and returns; it cannot loop over a whole archive. Both directions are
**resumable state machines** (the stackless option of `doc/zero-copy-chain.md`).

- **Create.** `step()` first calls `arc_io_reset` (the previous unit is dead now, D2), then `arc_add_step(64 KiB)`:
  at most 64 KiB of file data or one header. The write callback appends libarchive's block to `io->out`; the
  unit is `io->out`. When the walk is done the next step runs `archive_write_close` (D3) and returns the
  trailer, then 0. Memory: libarchive's 10 KiB block + 64 KiB + `out`, independent of archive size.
- **Extract/list.** The read callback is `filter_in_skip(previous)` then `filter_in_peek()`: zero-copy, bounded by
  the upstream unit. One header or one `archive_read_data_block()` per step. With `-O` (and unzip `-p`) the
  pointer from `archive_read_data_block` is returned as the unit directly: no copy.
- **`-f FILE`**: both sides use the `_open_fd` variants; `out` stays empty, `step` returns empty units until done
  (`fd_filter_op` loops over empty units).
- **Operands** are taken off `in.files` in `setup()` (D4); the archive stream is always `in` (stdin or upstream).
- The same code serves `filter_run` and a chain; both only call `step()`. Every loop checks `sh_interrupt_poll()`;
  `EPIPE` on the output is already quiet.

Rejected: a sink callback into a downstream `buffer*` (a stage has none, D1); `lib/walk` instead of
`archive_read_disk` (it carries hard links, xattrs, ACLs, sparse maps that `lib/walk` would have to learn);
`archive_match` (D5); a `compress` stage (D10).

## 2. Per-archiver plans

Conformance hierarchy, highest wins: the named reference implementation on this machine (`tar` 1.35, `cpio`
2.15, `unzip` 6.00, `zip` 3.0), then its manual, then POSIX.1-2024 `pax` where it applies. Every option an
archiver omits is a documented omission in its `help_*` text, otherwise a `BUGS` entry.

### 2.1 `tar` (target: GNU tar 1.35; built on `archive_read_*` + `archive_write_*` + `archive_read_disk`/`write_disk`)

| Group | Options | Task |
|---|---|---|
| operations | `-c -x -t` (done); `-r -u -A --delete -d`/`--diff` | T13 |
| command line | old style `tar cvf f d`, positional `-C`, `--long=value` | T3, T4, T5 |
| archive file | `-f F` (`-` = stdin/stdout, the chain), `-b N`, `--totals`, `-V LABEL` accepted | T1, T2, T11d |
| compression | `-z -j -J -Z -a -I PROG --gzip --bzip2 --xz --compress --lzma --lzip --lzop --lz4 --zstd` (read: auto-detect) | T6 |
| formats | `-H`/`--format=v7\|ustar\|oldgnu\|gnu\|pax\|posix` (default `gnu`) | T11a |
| selection | `--exclude=P -X F --exclude-from -T F --files-from --null --no-recursion --recursion --wildcards --no-wildcards --anchored --no-anchored --wildcards-match-slash --no-wildcards-match-slash --exclude-vcs --exclude-backups -N D --newer --after-date --newer-mtime` | T7, T8, T11b |
| create attrs | `-h --hard-dereference -P --one-file-system --owner --group --numeric-owner --mode --mtime --remove-files -S --sparse --no-recursion` | T11 |
| extract | `-p --same-permissions --same-owner --no-same-owner -k --keep-old-files --skip-old-files --keep-newer-files --overwrite -U --unlink-first -m --touch -O --to-stdout --strip-components --no-same-permissions` | T9, T10 |
| output | `-v -vv`, `-tv`, messages, exit statuses 0/1/2 | T12 |
| misc | `--warning=`, `--ignore-failed-read`, `--utc`, `-l`, `-w` (refused) | T14 |
| rename | `--transform`/`-s` | T17 (optional) |

Out of scope (documented omissions): multi-volume (`-M -L --multi-volume`), `--listed-incremental`/`-g`,
`--sparse-version`, `--to-command`, `--checkpoint*`, `--rsh-command`/remote `host:file`, `--index-file`,
`--selinux --acls --xattrs` on create (pax only, by T11a), `--atime-preserve`, `-W`/`--verify`, `--lzma` spelled
via external program.
Tests: `tests/builtin-tar.sh` (42 checks today, kept green), one case in `tests/fixed.sh` per task,
`tests/archive-compat.sh` against GNU tar and bsdtar (T15). Done: section 4.

### 2.2 `cpio` (target: GNU cpio 2.15 and POSIX `pax -x cpio`; libarchive cpio writers/readers)

| Group | Options |
|---|---|
| modes | `-o`/`--create` (**names from the input stream**: `find . \| cpio -o`), `-i`/`--extract`, `-p DIR`/`--pass-through`, `-t`/`--list` |
| archive | `-F F`/`--file`, `-I F`, `-O F`, `-H newc\|odc\|bin\|crc\|ustar\|tar` (default `bin` for GNU, `newc` accepted), `-0`/`--null`, `-A` is out of scope |
| extract | `-d` make dirs, `-m` keep mtime, `-u` overwrite, `-r` interactive rename (refused), `--no-absolute-filenames`, `-f` pattern inverse, patterns as operands (`arc_sel`, **glob semantics**: cpio patterns are wildcards by default) |
| misc | `-v`, `-V`, `-L` dereference, `-a` reset atime, `--quiet` |

Built on A1, A2, A4 (`arc_names` over the stream), A5, A6, A9. Pass-through is `arc_add` straight into
`arc_ext` through no archive: the walker's entries feed the extractor (a `arc_io` with an in-memory pipe is the
fallback if that is not possible; decided in task C3). Out of scope: `-A` append, `--rsh-command`, `-C` block size
is accepted. Tests: `find d | cpio -o -H newc | cpio -it`, round trips both ways with `/usr/bin/cpio`, `-p`.

### 2.3 `zip` and `unzip` (targets: Info-ZIP zip 3.0, unzip 6.00; libarchive zip writer/reader)

| Builtin | Options |
|---|---|
| `zip OUT [files]` | `-r -j -q -0..-9 -x PAT... -i PAT... -@ (names from stdin) -u -f -d -m -y -T -c (refused) -P PW (traditional) -e (refused: prompts) -` `OUT=-` streamed zip (data descriptors) |
| `unzip ARCHIVE [members]` | `-l -v -t -p -q -o -n -j -d DIR -x PAT -a (text, refused) -Z (zipinfo, refused) -P PW` |

Reading from a pipe uses `archive_read_support_format_zip_streamable`, from a file `_seekable` (the builtin
picks by `fstat`). AES encryption is unsupported and says so; `zip64` is whatever libarchive writes. `-u -f -d`
rewrite through `arc_rewrite` (A11). `unzip -p` is the `to_unit` flag of `arc_ext`. Out of scope: self-extracting
archives, `-F/-FF` repair, split archives, `zipinfo`. Tests: round trips with `/usr/bin/zip` and `/usr/bin/unzip`, `-l` output byte
compared with Info-ZIP's for a fixed tree (the time column is locale/tz bound: compared field-wise).

### 2.4 `pax` (target: POSIX.1-2024 `pax`; **the conformance spec of the layer**)

`pax` (list), `-r` (read), `-w` (write), `-rw` (copy), `-f`, `-x pax|ustar|cpio`, `-s repl`, `-n`, `-k`, `-p string`,
`-v`, `-d`, `-H`, `-L`, `-X` (accepted), `-b size`, `-a`, `-c` (invert patterns), `-i` (refused), `-t`, `-u`. Tests are written from the POSIX page
first (P1) and reused for tar and cpio where behaviour is shared. `-s` and tar's `--transform` need the same
ERE substitution, so both wait for `text/dfa` to offer a replace API (T17, P4).

### 2.5 Others

- `ar` (O1): `archive_write_set_format_ar_svr4`; `ar t|x|r|d|q|p`, `ar -tv`, `s` accepted. Target: GNU ar (`binutils`).
- Read-only formats (O2): already served by `tar`'s autodetect (7z, iso9660, rar, mtree, xar, cab, lha, rpm); the task is
  a test per format fixture and a sentence in `help_tar`. No new builtin.
- Not planned: `shar`, `xar` write, `rar` write, `7z` write (no libarchive writer worth the size, and no
  standard behaviour to follow).

## 3. Order

Details and dependencies are in `TODO.md` section 23a. Shape:

```
T0 -> A1 -> T1 -> A2 -> A5 -> T2 -> A8 -> T6 -> T3 -> T4 -> T5
         A3 -> T7 -> A4 -> T8   (T8 needs T5 for `-C` lines in a list)
         A6 -> T9 -> A7 -> T10 -> A10 -> A9 -> T12 -> T11a..d -> A11 -> T13a..e -> T14 -> T15 -> T16
                                                T12 -> C1..C4 | Z1..Z6 | P1..P4 | O1 O2     (after the layer is stable)
T17 optional, after text/dfa grows a replace API.
```

T1 is first among the code tasks because it fixes behaviour that is a bug today (`tar -tf -` on a pipe); the options
asked for (`--no-recursion`, `--files-from`, `--exclude`) follow as soon as the walker and the matcher exist.

## 4. What counts as finished

- **tar**: T0-T16 done; every T14 option not implemented is in the help text; `tests/archive-compat.sh` passes
  against GNU tar and bsdtar; `BUGS` has no tar entry; `size` delta for the whole builtin recorded in the ChangeLog.
- **Layer**: A1-A11 done, each function used by at least two builtins or recorded as tar-only (then it moves back to
  `static`).
- **cpio, zip, unzip, pax, ar**: each builtin is below ~300 lines of its own, its options are in the tables above or in
  the help text as omissions, its tests pass against the system implementation.
- Per task, always: a regression case (`tests/fixed.sh`, or the archiver's own test file), a `fixes/NN-*.patch`, a
  `ChangeLog` entry before the commit, `BUGS`/`TODO.md` updated, POSIX `sh` scripts, short comments, boolean struct
  members as one-bit fields, `str_len`/`byte_copy`/`alloc` and not libc.
