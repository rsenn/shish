# `;&` in `case` — status report (2026-12-30)

Plan: `doc/case-fallthrough.md`. Sources: `git log 59833684..HEAD`, `git status`,
`git diff`. Report only — no file under `src/`, `tests/` or `tools/` was changed.

## Committed: tasks 1-4

- 104db8b3 — task 1: token `T_SEMI_AND` (`src/parse.h`, `src/parse/parse_tokens.c`)
- 75f613e6 — task 2: lexer recognizes `;&` (`src/parse/parse_simpletok.c`)
- eb1a9443 — tasks 3-4: `ncasenode.fallthru` bit (`src/tree.h`); `;&` as clause
  terminator (`src/parse/parse_case.c`)

These three commits have no `ChangeLog` entries.

## Working tree: task 5

`src/eval/eval_case.c` is edited in the working tree and **not committed**; it is
left as is for this report.

## Failed planner task t6

The planner's task `t6` (its own numbering: the evaluator change, plan task 5) failed:
the worker was stopped for writes outside its files, and its check used
`build/native`, which the repo rules forbid; only `build/x86_64-linux-gnu` may be
used. Plan tasks 6-12 are open.

## BUG: `;&` does not parse

    ./shish -c "case a in a) echo 1 ;& b) echo 2 ;; esac"

says `unexpected token NAME, expecting |,)`. Cause: in
`src/parse/parse_simpletok.c` the worker's `;&` branch sets `advance = 0`, so the
`&` is read again as the next character. The plan's code has no such line. Not fixed.

## No test coverage yet

`ctest -R "case|fixed"` passes, so no test exercises `;&` yet (task 10 not done).

## Next

1. Fix the lexer: drop `advance = 0` so the branch matches the plan.
2. Check and commit task 5, building only in `build/x86_64-linux-gnu`.
3. Tasks 6-9 (printer, binary AST, JSON, JS tools), then the tests (task 10), 11 and 12.
4. Add the missing `ChangeLog` entries for 104db8b3, 75f613e6, eb1a9443.
