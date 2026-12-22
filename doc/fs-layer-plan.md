# Plan: a transparent file system layer

Status: **plan, nothing implemented** (2026-12-22).

## Goal

Builtins and redirections work on archive members (and later other sources) as on files:

```sh
mount src.tar /mnt/src
grep -r main /mnt/src
echo note >/mnt/src/NOTES
umount /mnt/src            # the archive is rewritten here
```

External programs see only real files; that is accepted.

## Calls to cover

Rough grep of `src/`, `lib/`, `text/` (approximate call sites).

| group | calls |
|---|---|
| metadata | `stat` 60, `lstat` 19, `access` 14, `fstat` 4 |
| directories | `opendir` 9, `readdir` 7, `closedir` 7, `chdir` 4, `fchdir` 1, `getcwd` 1 |
| changes | `unlink` 19, `rename` 9, `rmdir` 6, `mkdir` 4, `link` 4, `symlink` 2, `readlink` 10 |
| attributes | `chmod` 4, `fchmod` 3, `chown` 2, `lchown` 1, `utime` 2, `truncate` 1, `mkfifo` 1 |
| descriptors | `open` 37, `read` 26, `write` 13, `lseek` 6, `mmap` 3, `close` 71 |

## Design

`lib/fs.h`, one `fs_<call>()` per system call, same arguments and `errno` as POSIX:

```c
struct fs_ops {
  int (*open)(void* fs, const char* path, int flags, mode_t mode);
  int (*stat)(void* fs, const char* path, struct stat* st, int flags); /* AT_SYMLINK_NOFOLLOW */
  void* (*opendir)(void* fs, const char* path);
  struct dirent* (*readdir)(void* fs, void* dir);
  int (*closedir)(void* fs, void* dir);
  int (*unlink)(void* fs, const char* path, int flags); /* AT_REMOVEDIR */
  /* rename, mkdir, link, symlink, readlink, chmod, chown, utime, truncate */
  ssize_t (*read)(void* file, void* x, size_t n);
  ssize_t (*write)(void* file, const void* x, size_t n);
  int (*close)(void* file);
};
```

- **Mount table:** (prefix, ops, data). `fs_*()` picks the longest prefix of the canonical path;
  no match is the native system call. `..` is resolved before the lookup.
- **No mounts, no cost:** the lookup is one test of an empty table. `-DFS_LAYER=OFF` turns every
  `fs_*` into the plain call.
- **POSIX shapes, not WASI:** all callers are POSIX, and wasi-libc provides it on WASI. From WASI
  only the idea of a replaceable root is taken.
- **Descriptors:** a virtual file gets a real placeholder fd (`/dev/null`), so numbers stay unique
  and `dup2` works; the fd table maps it to the file object and sets its `rb.op`/`wb.op`.
- **Real fd needed** (external program, `mmap`, libarchive): copy the member to a temporary file,
  and copy it back on close if it was written.

## Archive backend

- Mount reads the member list once: an array sorted by path (lookup and `readdir` by search).
- Reading a member of a compressed archive is sequential; extract to the arena or a temporary file
  when it is opened out of order.
- Writes go to temporary files. `umount` (and shell exit) writes a new archive and renames it over
  the old one, reusing the `tar --delete` rewrite code. An interrupted shell leaves the old archive.
- `mount` without `-w` is read-only (`EROFS`).

## Steps

1. `lib/fs.h` with the native backend only; convert path calls (metadata, directories, changes)
   module by module. No behaviour change; record the size before and after.
2. A test that no file under `src/` calls these functions directly (as `tests/builtin-map.sh`
   checks the tree).
3. `mount`/`umount` builtins and a read-only tar backend; `ls`, `cat`, `find`, `grep -r` work.
4. Descriptors: redirections to and from mounts.
5. Writable mounts and the rewrite on `umount`.
6. Other formats through libarchive (zip, cpio), then the in-memory file system for WASM.

## Open points

- Does a subshell's `mount` stay inside it? (Proposal: yes, snapshot the table like functions.)
- A forked child that writes to a mount: its changes are lost. Fail the open with `EROFS`?
- `cd` into a mount: `getcwd` and external programs need a real directory; refuse to start
  programs there, or `cd` them to the archive's directory?
- How libarchive's disk reader and writer (4 files) go through the layer: replace them, or keep
  temporary files.
