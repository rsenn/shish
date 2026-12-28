# lib/ index (read this first; paths relative to lib/)
Generic primitives with no shell dependency. One function per file: <module>/<module>_<verb>.c, header <module>.h.

Task -> files:
- bytes and strings: byte/, str/ (byte.h, str.h)
- growing strings: stralloc/ (stralloc.h), also openreadclose, readclose, slurp
- string views: strview/ (strview.h)
- number formatting / parsing: fmt/, scan/ (fmt.h, scan.h), escapes: scan/scan_unescape.c
- buffered I/O: buffer/ (buffer.h)
- memory: alloc/ (alloc.h), arena/ (arena.h, bump allocator), mmap/ (mmap.h)
- files and directories: open/ (open.h, open_hook), dirlist/ (one directory), walk/ (a tree)
- paths and globbing: path/ (path.h), unix/glob.c (glob.h, where libc has none)
- dates and TZ: date/ (date.h: date_parse, date_tz_enter, date_tz_leave)
- containers: hashmap/ (hashmap.h), byteset/ (byteset.h, character classes)
- signals, child processes: sig/ (sig.h), wait/ (wait.h)
- options and error messages: shell/ (shell.h: shell_getopt, shell_getopt_long, shell_error)
- UTF-8: utf8/ (utf8.h)
- integer types, byte order, LEB128: typedefs.h, uint8.h to uint64.h, uleb128/
- Windows replacements: unix/ (unix.h, windoze.h: use `#if WINDOWS_NATIVE`)
- random numbers: uint32/

Key files:
arena.h 90 - whole arena released or rewound at once
buffer.h 333 - the buffer struct and every buffer_* call
stralloc.h 201 - {s, len, a} growing string
path.h 86 - path_*, PATH_LIST_FOREACH
sig.h 156 - two tiers for changing a signal's disposition, read before using
walk.h 106 - walk the tree below a root, one visit per walk_read()
dirlist.h 52 - a directory read into one packed blob in the caller's arena
hashmap.h 77 - open addressing, string keys
date.h 22 - accepted date strings are listed here
path/path_fnmatch.c 400 - pattern matching
unix/glob.c 311
date/date_parse.c 266
