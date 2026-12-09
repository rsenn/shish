// Interactive shish (-DWASI_TTY=ON flavour) under web/wasi-host.js with scripted keys:
//   . ./cfg-cmake.sh; builddir=build/wasi-tty cfg-wasi -DWASI_TTY=ON; cmake --build build/wasi-tty
// Skipped without build/wasi-tty/shish-web.wasm.
import { test, expect } from "bun:test";
import { existsSync } from "node:fs";
import { createVfs, createHost, scriptedInput } from "../web/wasi-host.js";

const wasmPath = new URL("../build/wasi-tty/shish-web.wasm", import.meta.url).pathname;
const have = existsSync(wasmPath);
const mod = have ? await WebAssembly.compile(await Bun.file(wasmPath).bytes()) : null;

async function session(keys) {
  const out = [];
  const host = createHost({ vfs: createVfs({ "/etc/motd": "hello\n" }), input: scriptedInput(keys), onStdout: b => out.push(Buffer.from(b)), onStderr: b => out.push(Buffer.from(b)) });
  const inst = await host.spawn(mod, { args: ["shish", "-i"], tty: true });
  return { rc: inst.start(), text: Buffer.concat(out).toString() };
}

test.skipIf(!have)("only the two wasi_tty imports beyond preview1", () => {
  const names = WebAssembly.Module.imports(mod).filter(i => i.module !== "wasi_snapshot_preview1").map(i => i.module + "." + i.name);
  expect(names.sort()).toEqual(["wasi_tty.tcgetattr", "wasi_tty.tcsetattr"]);
});

test.skipIf(!have)("prompt, command, Ctrl-D ends the shell", async () => {
  const r = await session(["echo hi\n", "\x04"]);
  expect(r.text).toContain("echo hi\r\nhi\r\n");
  expect(r.rc).toBe(0);
});

test.skipIf(!have)("exit status of the session", async () => {
  expect((await session(["exit 3\n"])).rc).toBe(3);
});

test.skipIf(!have)("read builtin takes a cooked line", async () => {
  const r = await session(["read x\n", "abc\n", "echo got $x\n", "\x04"]);
  expect(r.text).toContain("got abc\r\n");
});

test.skipIf(!have)("cat reads the VFS", async () => {
  expect((await session(["cat /etc/motd\n", "\x04"])).text).toContain("hello\r\n");
});
