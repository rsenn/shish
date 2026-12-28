# Builtins

Every builtin is a compile-time choice. The shell you ship contains the
ones you asked for and nothing else — which is what makes both the
[container](containers.md) and the [WebAssembly](wasm.md) story work: the
utilities a script needs are inside the binary, not on a `PATH`.

## The three sets

`cmake/Builtins.cmake` defines them.

**Minimal** — the shell language itself, plus what POSIX requires a shell
to provide:

```
[ alias break cd command continue eval exec exit export expr getopts hash
history jobs kill local printf pwd read readonly return set shift source test
times trap type ulimit umask unset wait
```

**Default** — the minimal set plus `echo`, `true`, `false`, `help` and
`fdtable`. This is what a plain `cfg` build gives you.

**Extra** — the reason a shish container image can be a single file:

```
awk basename cat chgrp chmod chown compress cp cut date digest dirname dirs dump
env find free grep head hostname id link ln ls mkdir mkfifo mktemp mv nl paste pgrep
pkill popd ps pushd readlink realpath rm rmdir sed seq skill sleep snice sort
split stat tail tee timeout touch tr uname uncompress uniq unlink uptime vmstat
wc which xargs
```

`src/builtin/builtins.map` is the one list these come from (name, source file,
tier); the lists above are generated from it. `compress` and `uncompress` are
the whole family of compressors and decompressors under their usual names
(`gzip`, `bzip2`, `xz`, `zstd`, `zcat`, `gunzip`, ...), see below.

`chown` and `chgrp` are one source file too (`builtin_chown.c`, one walker), and so are `skill` and
`snice` (`builtin_snice.c`). `stat` and `ps` both need user and group names; that lookup is
`src/builtin/core/id_name.c`, compiled when either is on.

`cp` and `mv` are one source file (`builtin_cp.c`, one function that looks at
`argv[0]`); `mv` also needs `rm`'s tree removal, so enabling `mv` compiles
`builtin_rm.c` too.

`rm`, `chmod -R`, `cp -R` and `find` walk directory trees with `lib/walk`; `ls` and tab completion read
directories with `lib/dirlist`. Neither follows a symlink unless the utility's options say so; see
[directory-walk.md](directory-walk.md).

These are off by default. Turn them on and a script stops needing
coreutils (or `grep`/`sed`):

```sh
$ shish -c 'PATH=; mkdir -p a/b; echo hi > a/b/f; cat a/b/f; rm -r a'
hi
$ shish -c 'PATH=; printf "a\nb\nc\n" | grep b | sed s/b/B/'
B
```

`src/builtin/core/` (coreutils), `src/builtin/extra/` and `src/builtin/filter/` are
where these live in the tree (as opposed to `src/builtin/` for the language's own
required builtins); a builtin goes there when it stands in for an external program
rather than implementing shell syntax. `find`, `grep` and `sed` are the larger ones and get their
own subsystem under `text/` (see "Regex backend" below) instead of living
entirely in one `builtin_*.c` file.

## Process and system information

`ps`, `pgrep`, `pkill`, `skill`, `snice`, `free`, `vmstat` and `uptime` read `/proc` and are Linux
only. In a container with no procps they are what is left to look at and signal processes:

```sh
$ shish -c 'ps -o pid,user,args -p 1; free -m; uptime -p; pkill -x sleep'
```

`ps` takes `-e -A -f -p LIST -o KEYWORDS` (`pid ppid pgid sid uid user ni stat tty stime time comm
args`, `name=HEADING`); `-x`, `-a` and the sort options are not there. `pgrep`/`pkill` match
extended regular expressions. `skill` and `snice` refuse to run without a tty, user, pid or command
expression. `stat -c` supports the common GNU conversions (`%n %N %s %a %A %F %u %U %g %G %i %h %x %y
%z %X %Y %Z`, flags `-` and `0`, a width); `seq` is integers only. `chown` and `chgrp` take
`-R -h -f` and a name or a number; names come from `/etc/passwd` and `/etc/group`.

## Choosing

```sh
cfg -DBUILTINS=all                        # everything
cfg -DBUILTIN_CAT=ON -DBUILTIN_MKDIR=ON   # just these two on top of the default set
cfg -DBUILTIN_HISTORY=OFF                 # and this one off
```

The configure step writes `<builddir>/src/builtin_config.h`, which is
what `src/builtin/builtin_table.c` is compiled against. Nothing you left
out is linked in.

With autotools, the same choice is
`./configure --enable-builtins="cat mkdir rm"`.

### Sets

`-DBUILTINS=...` picks whole sets, separated by `;`, `,` or blanks:

```sh
cfg -DBUILTINS=harness
cfg -DBUILTINS="posix textutils"
```

| word | effect |
|---|---|
| none | the default set |
| `minimal`, `posix` | replaces the default set ([Base sets](#base-sets)) |
| `coreutils textutils procps harness compress archiver` | adds that group ([Group templates](#group-templates)) |
| `all` | every builtin |

It stays in the cache until you set it again (`-DBUILTINS=` empties it). `BUILTIN_<NAME>` wins over it.

### Lists

`-DENABLE_BUILTINS=...` and `-DDISABLE_BUILTINS=...` take builtin and group names, separated by `;`, `,` or blanks
(`coreutils textutils procps harness compress archiver posix minimal all`):

```sh
cfg -DENABLE_BUILTINS="textutils cat ls" -DDISABLE_BUILTINS=awk
```

A `+` or `-` in front of an entry turns it on or off, whichever list it is in; entries apply left to right:

```sh
cfg -DENABLE_BUILTINS="+harness +posix -compress -archiver"
```

They act once: each named builtin gets `BUILTIN_<NAME>=ON` or `OFF`, which stays, and the list is not cached.
A name in both is off. `compress` means the group (`compress uncompress`).

### Base sets

These replace the default set, CMake only:

| `BUILTINS` | builtins |
|---|---|
| `posix` | what the POSIX Shell Command Language calls built-in: `. : alias bg break cd command continue eval exec exit export false fc fg getopts hash jobs kill pwd read readonly return set shift times trap true type ulimit umask unalias unset wait` (and `source`) |
| `minimal` | the same without `false kill pwd true`, which are also programs in `/bin` |

- `echo`, `printf`, `test` and `[` are utilities, not shell builtins, so neither set has them. Without them a
  script runs the `/bin` program; add one with `-DBUILTIN_ECHO=ON`.
- `newgrp` is not implemented. `:` is built in every configuration.
- Groups and `BUILTIN_<NAME>` add to a base set; `all` overrides it, and `minimal` overrides
  `posix`. Debug builds still have `dump`.
- Either of the two also leaves the non-POSIX `${v:off:len}` and `${v/pat/rep}` out of the shell language, unless
  `ENABLE_PARAM_RANGE` or `ENABLE_PARAM_REPLACE` is `ON` (see [Building](building.md)).

### Group templates

Package-shaped sets of the extra builtins (`cmake/BuiltinGroups.cmake`, mirrored in `configure.ac`):

| `BUILTINS` | configure switch | builtins |
|---|---|---|
| `coreutils` | `--enable-coreutils-builtins` | `basename cat chgrp chmod chown cp cut date dirname env find head hostname id link ln ls mkdir mkfifo mktemp mv nl paste readlink realpath rm rmdir seq sleep sort split stat tail tee timeout touch tr uname uniq unlink wc which xargs` |
| `textutils` | `--enable-textutils-builtins` | `awk grep sed` |
| `procps` | `--enable-procps-builtins` | `free pgrep pkill ps skill snice uptime vmstat` |
| `harness` | `--enable-harness-builtins` | the three groups above |
| `compress` | `--enable-compress-builtins` | the `compress` and `uncompress` switches (gzip, bzip2, xz, zstd, ... front ends) |
| `archiver` | `--enable-archiver-builtins` | `tar` |
| `all` | `--enable-all-builtins` | every builtin |

- Every group is off by default and adds to the minimal and default tiers; groups add to each other.
- `harness` leaves out compression, archiver and the loose extras (`digest dirs pushd popd dump fetch`);
  compression and archiver are independent switches, not part of it.
- `all` wins over the groups (CMake warns if both are given); an explicit
  `-DBUILTIN_<NAME>=ON|OFF` wins over a group.
- A source shared by several switches (`builtin_chown.c`, `builtin_rm.c`, `builtin_compress.c`,
  `id_name.c`, `text/dfa`, `text/awk`, `text/sed`) is compiled once, whichever switch asks for it.
- `digest` is a checksum tool, so it is in no group; `--enable-all-builtins` leaves it out because only the
  CMake build fetches its sources.

## Options

Every builtin that parses options accepts `--help` (help text on stdout, status 0), and exits with status 2 after printing
`name: -Z: invalid option` and a `usage:` line for a bad one. Most also take GNU-style long options (`sort --reverse`,
`grep --ignore-case`, `date --date=@0 --iso-8601=seconds`, `ls --color[=yes|no|auto]`); the help text of each lists them.
Long options are exact (no abbreviations), `--name=value` and `--name value` both work, and options are not permuted
after the first operand. `set` and `sh` keep their own `--` handling. Design: `doc/getopt-long.md`.

## Compression codecs

`compress` and `uncompress` sit on libarchive: a system copy when cmake finds
one, otherwise libarchive and every codec library it needs are built from
source. Each codec has its own switch, all `ON`:

| option | codec | builtins it provides |
|---|---|---|
| `LIBARCHIVE_GZIP` | zlib | `gzip` `gunzip` `zcat` |
| `LIBARCHIVE_BZIP2` | bzip2 | `bzip2` `lbzip2` `bzcat` `lbzcat` |
| `LIBARCHIVE_LZMA` | liblzma | `xz` `unxz` `xzcat` `lzma` `lzcat` `lz` |
| `LIBARCHIVE_ZSTD` | zstd | `zstd` `unzstd` `zstdcat` |
| `LIBARCHIVE_LZ4` | lz4 | `lz4` `lz4cat` |
| `LIBARCHIVE_LZO` | lzo2 | `lzop` `lzopcat` |

A codec that is switched off is not built and its names are not in the table,
which is what makes a small WebAssembly build possible (see [WebAssembly](wasm.md)):

```sh
cfg -DBUILTINS=all -DLIBARCHIVE_ZSTD=OFF -DLIBARCHIVE_LZ4=OFF -DLIBARCHIVE_LZO=OFF
```

## Regex backend: `text/dfa` or `regex.h`

`sed` always matches via `text/dfa` (an in-tree, from-scratch POSIX
BRE/ERE engine, `text/dfa.h`) — no libc dependency, so it works the same
way on a static/musl/dietlibc/WASM build as anywhere else. It needs
`s///`'s substitution machinery (`dfa_replace()`), which has no
`<regex.h>` equivalent, so it has no backend switch at all.

`grep`, `find -regex`, `expr`, `nl -b p`, `pgrep` and `pkill` can go either
way. `expr`, `find`, `nl`, `pgrep` and `pkill` call `src/re-compat.h`, one API (`rx_compile`, `rx_test`,
`rx_search`, `rx_prefix`, `rx_submatch`, ...) over both engines, limited to
what the two share (BRE or ERE, case folding, groups 1-9, search from an
offset, a subject that need not be NUL-terminated with `REG_STARTEND`):

```sh
cfg -DUSE_SYSTEM_REGEX=ON   # link the system's <regex.h> instead
```

Off (the default) is what makes `grep` work on a target with no libc
regex implementation at all (WASI's libc has none); on is smaller where
glibc/musl's `regex.h` is already being linked in for other reasons, and
picks up the host's own conformance/locale behavior instead of `text/dfa`'s.
Either way `grep`'s matching results should agree — see `tests/dev/dfa-diff.c`
for the differential test between the two.

## What a builtin costs

Not much. A default dynamic build is 197 KB stripped (186 KB of text);
the same build with `-DBUILTINS=all` is 392 KB (369 KB of
text), about 195 KB for the whole extra set; `compress`/`uncompress` link
libarchive. Static against glibc the default build is 1.2 MB, and with every
builtin and the bundled libarchive (all codecs) 2.8 MB.

## Precedence

A builtin is found before `PATH` is searched, as POSIX requires for the
special builtins and permits for the rest. To reach the real binary
anyway, call it by path:

```sh
/bin/cat file        # the coreutils one
command -p cat file  # the standard utility, via the default PATH
```

`type name` says which one you would get.
