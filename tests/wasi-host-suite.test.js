// Runs repo tests/*.sh that pass under web/wasi-host.js on build/wasi/shish.wasm.
// Skipped without build/wasi/shish.wasm (cfg-wasi). Scripts that need hard links, kill, modes,
// real /bin/date or the repo tree are not listed; see TODO.md section 22.
import { test, expect } from "bun:test";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { createVfs, createHost, scriptedInput } from "../web/wasi-host.js";

const dir = new URL("../tests/", import.meta.url).pathname;
const wasmPath = new URL("../build/wasi/shish.wasm", import.meta.url).pathname;
const have = existsSync(wasmPath);
const mod = have ? await WebAssembly.compile(await Bun.file(wasmPath).bytes()) : null;
const init = {};
if (have) for (const f of readdirSync(dir)) if (f.endsWith(".sh")) init["/tests/" + f] = readFileSync(dir + f);

const scripts = [
  "ast_harness.sh",
  "bourne-compat.sh",
  "bquote.sh",
  "builtin-awk.sh",
  "builtin-basename.sh",
  "builtin-cat.sh",
  "builtin-cut.sh",
  "builtin-date.sh",
  "builtin-digest.sh",
  "builtin-dirstack.sh",
  "builtin-expr.sh",
  "builtin-fc.sh",
  "builtin-grep.sh",
  "builtin-head.sh",
  "builtin-local.sh",
  "builtin-matrix.sh",
  "builtin-mkdir.sh",
  "builtin-mv.sh",
  "builtin-nl.sh",
  "builtin-paste.sh",
  "builtin-readlink.sh",
  "builtin-realpath.sh",
  "builtin-rmdir.sh",
  "builtin-sort.sh",
  "builtin-split.sh",
  "builtin-tee.sh",
  "builtin-trap.sh",
  "builtin-tr.sh",
  "builtin-uniq.sh",
  "builtin-wc.sh",
  "cmake-builtins.sh",
  "cmd-subst.sh",
  "debug.sh",
  "expand-brace.sh",
  "expand-fields.sh",
  "functions.sh",
  "here-doc.sh",
  "if.sh",
  "loop-while.sh",
  "term-complete.sh",
  "term-eof.sh",
  "term-vi.sh",
  "trace2seq.sh",
];
for (const f of scripts)
  test.skipIf(!have)(f, async () => {
    const out = [];
    const host = createHost({ vfs: createVfs(init), input: scriptedInput([]), onStdout: b => out.push(Buffer.from(b)), onStderr: b => out.push(Buffer.from(b)) });
    const inst = await host.spawn(mod, { args: ["shish", "/tests/" + f], env: { PWD: "/tests" }, tty: false });
    const rc = inst.start();
    const text = Buffer.concat(out).toString();
    expect(text).not.toContain("FAIL");
    expect(rc).toBe(0);
  });
