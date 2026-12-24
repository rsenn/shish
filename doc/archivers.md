# The tar builtin

This document has been replaced by the design and task list:

- **Design document:** `doc/tar-plan.md` — the why, the shared `src/archive/` layer, the per-archiver plans, and the order of work.
- **Task list:** `TODO.md` section 23a — the 31 bounded tasks (T0..T16 for tar, then cpio, zip, unzip, pax, ar, read-only formats), each with files, test, done condition, dependencies, and size gate.

The tar builtin is `src/builtin/filter/builtin_tar.c` (filter-tier, `BUILTIN_TAR`).
It is built on libarchive and the `src/archive/` layer (`arc_io`, `arc_add`, `arc_sel`, `arc_names`, `arc_ext`, `arc_filter_by_opt`, `arc_rewrite`).

See `doc/tar-plan.md` for the specification (target: GNU tar 1.35), and `TODO.md` §23a for the work queue.
