# notes/ index (read this first; paths relative to notes/)
Working notes: research, refactoring plans and porting strategies.

Missing builtins:
- builtin-coreutils.md - coreutils programs, smallest first
- builtin-util-linux.md - util-linux programs, smallest first

Pipelines and filters:
- new-filter-infrastructure.md - how a builtin joins an in-process pipeline
- cooperative-pipeline.md - pipeline stages as coroutines
- pipeline-binary-refactor.md - struct npipe as a binary operator
- pipeline-sequential.md - pipelines without fork()
- interruptible-builtins.md - research on interrupting in-process builtins

Refactoring and size:
- optional-subsystems.md - alias, history, job control follow their builtin switch
- signal-refactor.md - signal subsystem simplification

Ports and packaging:
- mingw-porting.md - mingw link failures and strategy
- wasm-package-plan.md - WASI/WASIX builds, Wasmer package
- wasm-playground-plan.md - shformat and shparse in the web playground
