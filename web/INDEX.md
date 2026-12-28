# web/ index (read this first; paths relative to web/)
Browser pages and the WASI host. Design: ../doc/wasi-host.md, ../doc/wasm.md

- wasi-host.js - WASI host for shish, QuickJS and the AI harness (ES module, no DOM)
- wasi-host-idb.js - keeps a VFS snapshot in IndexedDB
- index.html - shish (wasm) page
- runtests.html - tests/*.sh in the browser, Emscripten build
- testworker.js - worker that runs one test
