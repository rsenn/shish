// Runs the real build/wasi/shish.wasm under web/wasi-host.js: bun test tests/wasi-host-shish.test.js
// Skipped when build/wasi/shish.wasm does not exist (cfg-wasi).
import { test, expect } from "bun:test";
import { existsSync } from "node:fs";
import { createVfs, createHost, scriptedInput } from "../web/wasi-host.js";

const wasmPath = new URL("../build/wasi/shish.wasm", import.meta.url).pathname;
const have = existsSync(wasmPath);
const bytes = have ? await Bun.file(wasmPath).bytes() : null;

async function sh(script, init = {}) {
  const out = [], err = [];
  const vfs = createVfs(init);
  const host = createHost({ vfs, input: scriptedInput([]), onStdout: b => out.push(Buffer.from(b)), onStderr: b => err.push(Buffer.from(b)) });
  const inst = await host.spawn(bytes, { args: ["shish", "-c", script], tty: false });
  const rc = inst.start();
  return { rc, out: Buffer.concat(out).toString(), err: Buffer.concat(err).toString(), vfs };
}

const cases = [
  ["echo", "echo hi", 0, "hi\n"],
  ["exit status", "exit 7", 7, ""],
  ["redirect and cat", "echo a > /f; cat /f", 0, "a\n"],
  ["append", "echo a > /f; echo b >> /f; cat /f", 0, "a\nb\n"],
  ["initial vfs file", "cat /etc/motd", 0, "hello\n"],
  ["mkdir, cd, pwd, ls", "mkdir /d; cd /d; pwd; echo x > y; ls", 0, "/d\ny\n"],
  ["pipeline", "for i in 1 2 3; do echo $i; done | wc -l", 0, "3\n"],
  ["command substitution", "x=$(echo abc); echo ${x}d", 0, "abcd\n"],
  ["here-document", "cat <<EOF\nline\nEOF", 0, "line\n"],
  ["rm and test", "echo a > /f; rm /f; test -e /f || echo gone", 0, "gone\n"],
  ["mv", "echo a > /f; mv /f /g; cat /g", 0, "a\n"],
  ["glob", "touch /a1 /a2 /b1; echo /a*", 0, "/a1 /a2\n"],
  ["dev null", "echo x >/dev/null; cat /dev/null | wc -c", 0, "0\n"],
  ["dev zero", "head -c 5 /dev/zero | wc -c", 0, "5\n"],
  ["dev urandom", "head -c 7 /dev/urandom | wc -c", 0, "7\n"],
  ["mktemp", "f=$(mktemp); echo a > $f; cat $f; rm $f", 0, "a\n"],
  ["subshell cd", "mkdir /d; (cd /d; pwd); pwd", 0, "/d\n/\n"],
];
for (const [name, script, rc, out] of cases)
  test.skipIf(!have)(name, async () => {
    const r = await sh(script, { "/etc/motd": "hello\n" });
    expect(r.out).toBe(out);
    expect(r.rc).toBe(rc);
  });

test.skipIf(!have)("stderr goes to onStderr", async () => {
  const r = await sh("echo oops >&2");
  expect(r.err).toBe("oops\n");
  expect(r.out).toBe("");
});
