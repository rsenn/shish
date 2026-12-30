# `;&` in `case` — status report (2026-12-30)

Plan: `doc/case-fallthrough.md`. Sources: `git log 59833684..HEAD`, `git status`,
`git diff`. Report only — no file under `src/`, `tests/` or `tools/` was changed.

## Done

`;&` parses, runs, prints (`shformat`) and survives the binary AST. Tests: `tests/fixed.sh`
(fixes/567) and `tests/binary-ast.sh`. The option-off build rejects `;&`.

- 104db8b3, 75f613e6, eb1a9443: token, lexer, tree bit, parser.
- fixes/567: lexer consumes the `&`, evaluator, printer, binary AST, tests.

## JSON and JS tools

Plan tasks 8 and 9: `shparse` writes `"fallthru"`, and `tools/shast.js` reads, prints, dumps and
encodes it. Tests: `tests/binary-ast.sh`. All plan tasks are done.
