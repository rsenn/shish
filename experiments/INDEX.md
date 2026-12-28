# experiments/ index (read this first; paths relative to experiments/)
Prototypes, not part of any build.

task-pipeline/ - stackful coroutines for cooperative pipeline stages (see ../notes/cooperative-pipeline.md):
- task.h - coroutine API over libaco and Emscripten fibers
- test-task.c - chain of stages passing values
- test-task-buffers.c - the same with a lib/ buffer per stage
- build-test-task.sh - build both with gcc or emcc
