// Interactive shish (-DWASI_TTY=ON flavour) under web/wasi-host.js with scripted keys:
//   . ./cfg-cmake.sh; builddir=build/wasi-tty cfg-wasi -DWASI_TTY=ON; cmake --build build/wasi-tty
// Skipped without build/wasi-tty/shish-web.wasm.
import { test, expect } from "bun:test";
import { existsSync } from "node:fs";
import { createVfs, createHost, scriptedInput, ringPusher, ringDrain } from "../web/wasi-host.js";

const wasmPath = new URL("../build/wasi-tty/shish-web.wasm", import.meta.url).pathname;
const have = existsSync(wasmPath);
const mod = have ? await WebAssembly.compile(await Bun.file(wasmPath).bytes()) : null;

async function session(keys) {
  const out = [];
  const host = createHost({ vfs: createVfs({ "/etc/motd": "hello\n" }), input: scriptedInput(keys), onStdout: b => out.push(Buffer.from(b)), onStderr: b => out.push(Buffer.from(b)) });
  const inst = await host.spawn(mod, { args: ["shish", "-i"], tty: true });
  return { rc: inst.start(), text: Buffer.concat(out).toString() };
}

test.skipIf(!have)("only the three wasi_tty imports beyond preview1", () => {
  const names = WebAssembly.Module.imports(mod).filter(i => i.module !== "wasi_snapshot_preview1").map(i => i.module + "." + i.name);
  expect(names.sort()).toEqual(["wasi_tty.interrupted", "wasi_tty.tcgetattr", "wasi_tty.tcsetattr"]);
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

/* a running shell in a Worker: steps are [delayMs, "keys" | { resize: [rows, cols] }] */
async function live(steps, { rows = 24, cols = 80 } = {}) {
  const sabIn = new SharedArrayBuffer(32 + 65536),
    sabOut = new SharedArrayBuffer(32 + 65536);
  const push = ringPusher(sabIn);
  let text = "";
  const drain = ringDrain(sabOut, b => (text += Buffer.from(b).toString()));
  const worker = new Worker(new URL("./wasi-host-tty-worker.js", import.meta.url), { type: "module" });
  const done = new Promise(res => (worker.onmessage = e => res(e.data.rc)));
  worker.postMessage({ sabIn, sabOut, wasm: await Bun.file(wasmPath).bytes(), rows, cols });
  for(const [ms, k] of steps) {
    await new Promise(r => setTimeout(r, ms));
    if(typeof k === "string") push.push(k);
    else push.resize(...k.resize);
  }
  let timer;
  const rc = await Promise.race([done, new Promise(r => (timer = setTimeout(() => r("TIMEOUT"), 8000)))]);
  clearTimeout(timer);
  await new Promise(r => setTimeout(r, 100));
  drain.stop();
  worker.terminate();
  return { rc, text };
}

const ctrlC = "\x03";

test.skipIf(!have)("Ctrl-C stops a busy loop and the prompt comes back", async () => {
  const r = await live([[300, "while :; do :; done\n"], [500, ctrlC], [300, "echo back\n"], [300, "exit\n"]]);
  expect(r.text).toContain("back\r\n");
  expect(r.rc).toBe(0);
  expect(r.text).not.toContain("\x03");
});

test.skipIf(!have)("Ctrl-C ends sleep, status 130, shell state intact", async () => {
  const r = await live([[300, "sleep 100\n"], [500, ctrlC], [300, "echo $?\n"], [300, "exit 4\n"]]);
  expect(r.text).toContain("130\r\n");
  expect(r.rc).toBe(4);
});

test.skipIf(!have)("Ctrl-C through a function in a subshell", async () => {
  const r = await live([[300, "f() { while :; do :; done; }; (f)\n"], [500, ctrlC], [300, "echo $?\n"], [300, "exit 5\n"]]);
  expect(r.text).toContain("130\r\n");
  expect(r.rc).toBe(5);
});

test.skipIf(!have)("Ctrl-C through a command substitution", async () => {
  const r = await live([[300, "echo $(sleep 100; echo x)\n"], [500, ctrlC], [300, "echo ok\n"], [300, "exit 6\n"]]);
  expect(r.text).toContain("ok\r\n");
  expect(r.rc).toBe(6);
});

test.skipIf(!have)("Ctrl-C through a pipeline", async () => {
  const r = await live([[300, "while :; do :; done | cat\n"], [500, ctrlC], [300, "echo ok\n"], [300, "exit 7\n"]]);
  expect(r.text).toContain("ok\r\n");
  expect(r.rc).toBe(7);
});

test.skipIf(!have)("trap on INT runs and the command goes on, trap '' INT ignores", async () => {
  const t = await live([[300, 'trap "echo trapped" INT; sleep 1; echo end\n'], [300, ctrlC], [1500, "exit 8\n"]]);
  expect(t.text).toContain("trapped\r\n");
  expect(t.text).toContain("end\r\n");
  const i = await live([[300, 'trap "" INT; sleep 1; echo survived\n'], [200, ctrlC], [1500, "exit 9\n"]]);
  expect(i.text).toContain("survived\r\n");
  expect(i.rc).toBe(9);
});

test.skipIf(!have)("terminal size: the start-up report, then a resize", async () => {
  const r = await live([[300, "echo $LINES $COLUMNS\n"], [200, { resize: [30, 100] }], [300, "echo $LINES $COLUMNS\n"], [200, "exit\n"]], { rows: 24, cols: 80 });
  expect(r.text).toContain("24 80\r\n");
  expect(r.text).toContain("30 100\r\n");
});

test.skipIf(!have)("an AbortSignal is a Ctrl-C: the running command list stops, the prompt returns", async () => {
  const ac = new AbortController();
  const out = [];
  const host = createHost({
    input: scriptedInput(["echo go; sleep 5; echo after\n", "echo next\n", "\x04"]),
    onStdout: b => {
      out.push(Buffer.from(b));
      if(Buffer.concat(out).toString().includes("go\r\n")) ac.abort();
    },
  });
  const inst = await host.spawn(mod, { args: ["shish", "-i"], tty: true, signal: ac.signal });
  inst.start();
  const text = Buffer.concat(out).toString();
  expect(text).toContain("go\r\n");
  expect(text).not.toContain("\r\nafter\r\n");
  expect(text).toContain("next\r\n");
});
