/**
 * Headless tests for web/wasi-host.js (wasi-host.md 7.10).  bun:test.
 * No real .wasm except the two hand-encoded proc_exit modules.
 */
import { test, expect } from "bun:test";
import { createVfs, createHost, scriptedInput, ringInput, ringPusher } from "../web/wasi-host.js";

const enc = new TextEncoder(),
  dec = new TextDecoder();
const S = s => enc.encode(s);
const str = b => dec.decode(b);
const cat = list => {
  let n = 0;
  for(const b of list) n += b.length;
  const out = new Uint8Array(n);
  let o = 0;
  for(const b of list) {
    out.set(b, o);
    o += b.length;
  }
  return out;
};
const mem = i => ({ m: new Uint8Array(i.memory.buffer), d: new DataView(i.memory.buffer) });
const put = (i, ptr, b) => new Uint8Array(i.memory.buffer).set(b, ptr);
const path = (i, ptr, s) => {
  const b = S(s);
  put(i, ptr, b);
  return b.length;
};

async function mk(o = {}) {
  const vfs = createVfs(o.init);
  const out = [];
  const host = createHost({ vfs, input: o.input || scriptedInput([]), onStdout: b => out.push(b), size: o.size });
  const inst = await host.spawn(null, { tty: o.tty !== false });
  return { vfs, host, inst, out, echo: () => str(cat(out)) };
}
function open(i, p, oflags = 0, fdflags = 0, dirflags = 1, dirfd = 3) {
  const len = path(i, 3000, p);
  const e = i.wasi.path_open(dirfd, dirflags, 3000, len, oflags, 0n, 0n, fdflags, 620);
  return { e, fd: mem(i).d.getUint32(620, true) };
}
function readFd(i, fd, max = 256) {
  const { m, d } = mem(i);
  d.setUint32(600, 1024, true);
  d.setUint32(604, max, true);
  const e = i.wasi.fd_read(fd, 600, 1, 608);
  const n = d.getUint32(608, true);
  return { e, n, bytes: m.slice(1024, 1024 + n), text: str(m.subarray(1024, 1024 + n)) };
}
function writeFd(i, fd, data) {
  const { m, d } = mem(i);
  const b = typeof data === "string" ? S(data) : data;
  m.set(b, 2048);
  d.setUint32(600, 2048, true);
  d.setUint32(604, b.length, true);
  const e = i.wasi.fd_write(fd, 600, 1, 608);
  return { e, n: d.getUint32(608, true) };
}
function setLflag(i, lflag) {
  const { d } = mem(i);
  i.tty.tcgetattr(0, 4000);
  d.setUint32(4012, lflag, true);
  return i.tty.tcsetattr(0, 0, 4000);
}
// (module (import "wasi_snapshot_preview1" "proc_exit" (func (param i32)))
//   (memory (export "memory") 1) (func (export "_start") (call 0 (i32.const N))))
const exitModule = n =>
  new Uint8Array([
    0x00,
    0x61,
    0x73,
    0x6d,
    0x01,
    0x00,
    0x00,
    0x00,
    0x01,
    0x05,
    0x01,
    0x60,
    0x01,
    0x7f,
    0x00,
    0x02,
    0x24,
    0x01,
    0x16,
    0x77,
    0x61,
    0x73,
    0x69,
    0x5f,
    0x73,
    0x6e,
    0x61,
    0x70,
    0x73,
    0x68,
    0x6f,
    0x74,
    0x5f,
    0x70,
    0x72,
    0x65,
    0x76,
    0x69,
    0x65,
    0x77,
    0x31,
    0x09,
    0x70,
    0x72,
    0x6f,
    0x63,
    0x5f,
    0x65,
    0x78,
    0x69,
    0x74,
    0x00,
    0x00,
    0x03,
    0x02,
    0x01,
    0x00,
    0x05,
    0x03,
    0x01,
    0x00,
    0x01,
    0x07,
    0x13,
    0x02,
    0x06,
    0x6d,
    0x65,
    0x6d,
    0x6f,
    0x72,
    0x79,
    0x02,
    0x00,
    0x06,
    0x5f,
    0x73,
    0x74,
    0x61,
    0x72,
    0x74,
    0x00,
    0x01,
    0x0a,
    0x08,
    0x01,
    0x06,
    0x00,
    0x41,
    n & 0x7f,
    0x10,
    0x00,
    0x0b,
  ]);

test("default skeleton: /tmp and a discarding /dev/null", async () => {
  const { inst, vfs } = await mk();
  expect(vfs.exists("/tmp")).toBe(true);
  const w = open(inst, "/dev/null", 0);
  expect(w.e).toBe(0);
  expect(writeFd(inst, w.fd, "discard me")).toEqual({ e: 0, n: 10 });
  expect(vfs.readFile("/dev/null").length).toBe(0);
  const r = readFd(inst, open(inst, "/dev/null", 0).fd, 16);
  expect(r.n).toBe(0);
});

test("/dev/zero and /dev/urandom generate data, writes are discarded", async () => {
  const { inst } = await mk();
  const z = readFd(inst, open(inst, "/dev/zero", 0).fd, 100);
  expect(z.n).toBe(100);
  expect(Array.from(z.bytes).every(b => b === 0)).toBe(true);
  const big = readFd(inst, open(inst, "/dev/zero", 0).fd, 100000);
  expect(big.n).toBe(65536); // a short read, capped at 64 KiB
  const r = readFd(inst, open(inst, "/dev/urandom", 0).fd, 64);
  expect(r.n).toBe(64);
  expect(Array.from(r.bytes).some(b => b !== 0)).toBe(true);
  const w = open(inst, "/dev/urandom", 0);
  expect(writeFd(inst, w.fd, "x")).toEqual({ e: 0, n: 1 });
});

test("snapshot and restore round-trip, devices left out", async () => {
  const { vfs } = await mk({ init: { "/a/b": "hello", "/a/c/d": new Uint8Array([0, 1, 255]), "/e": "x" } });
  vfs.symlink("/a/b", "/lnk");
  const snap = vfs.snapshot();
  expect(snap.v).toBe(1);
  expect(snap.nodes.some(n => n.p.startsWith("/dev/"))).toBe(false);
  expect(snap.nodes.find(n => n.p === "/lnk")).toMatchObject({ t: "symlink", l: "/a/b" });
  const copy = createVfs();
  copy.restore(structuredClone(snap));
  expect(copy.readdir("/a")).toEqual(["b", "c"]);
  expect(Array.from(copy.readFile("/a/c/d"))).toEqual([0, 1, 255]);
  expect(str(copy.readFile("/lnk"))).toBe("hello");
  expect(copy.stat("/a/b").mtimeMs).toBe(vfs.stat("/a/b").mtimeMs);
  expect(copy.readFile("/dev/null").length).toBe(0); // the skeleton is still there
});

test("rev changes with every mutation and only then", async () => {
  const { vfs, inst } = await mk();
  const r0 = vfs.rev();
  vfs.readFile("/dev/null");
  expect(vfs.rev()).toBe(r0);
  vfs.writeFile("/f", "x");
  const r1 = vfs.rev();
  expect(r1).not.toBe(r0);
  vfs.rename("/f", "/g");
  expect(vfs.rev()).not.toBe(r1);
  const r2 = vfs.rev();
  vfs.unlink("/g");
  expect(vfs.rev()).not.toBe(r2);
});

test("onPersist: called when the guest waits for input and when it ends, only if changed", async () => {
  const snaps = [];
  const vfs = createVfs();
  const host = createHost({ vfs, input: scriptedInput(["x\n"]), onPersist: s => snaps.push(s) });
  const inst = await host.spawn(null, { tty: true });
  expect(snaps.length).toBe(0);
  vfs.writeFile("/note", "kept");
  readFd(inst, 0, 16); // reads the line: the guest waited for input, tree changed
  expect(snaps.length).toBe(1);
  expect(snaps[0].nodes.find(n => n.p === "/note")).toBeTruthy();
  readFd(inst, 0, 16); // waits again, no change
  expect(snaps.length).toBe(1);
});

test("fd_filestat_get: fd 0-2 share one dev and are character devices, the preopen is another dev", async () => {
  const { inst } = await mk();
  const { d } = mem(inst);
  const stat = fd => {
    expect(inst.wasi.fd_filestat_get(fd, 4000)).toBe(0);
    return { dev: d.getBigUint64(4000, true), ino: d.getBigUint64(4008, true), type: d.getUint8(4016) };
  };
  const [a, b, c, p] = [stat(0), stat(1), stat(2), stat(3)];
  expect(a.type).toBe(2);
  expect(a.dev).toBe(b.dev);
  expect(b.dev).toBe(c.dev);
  expect(new Set([a.ino, b.ino, c.ino]).size).toBe(3);
  expect(p.type).toBe(3);
  expect(p.dev).not.toBe(a.dev);
});

test("preopen", async () => {
  const { inst } = await mk();
  const { d, m } = mem(inst);
  expect(inst.wasi.fd_prestat_get(3, 700)).toBe(0);
  expect(d.getUint8(700)).toBe(0);
  expect(d.getUint32(704, true)).toBe(1);
  expect(inst.wasi.fd_prestat_get(4, 700)).toBe(8);
  expect(inst.wasi.fd_prestat_dir_name(3, 710, 1)).toBe(0);
  expect(str(m.subarray(710, 711))).toBe("/");
});

test("path_open CREAT|TRUNC, fd_write, filestat", async () => {
  const { inst, vfs } = await mk();
  const o = open(inst, "/x", 1 | 8);
  expect(o.e).toBe(0);
  expect(writeFd(inst, o.fd, "hello").n).toBe(5);
  expect(inst.wasi.fd_close(o.fd)).toBe(0);
  expect(str(vfs.readFile("/x"))).toBe("hello");
  const len = path(inst, 3000, "/x");
  expect(inst.wasi.path_filestat_get(3, 1, 3000, len, 800)).toBe(0);
  const { d } = mem(inst);
  expect(d.getUint8(816)).toBe(4);
  expect(d.getBigUint64(832, true)).toBe(5n);
  expect(open(inst, "/nope").e).toBe(44);
  expect(open(inst, "/x", 1 | 4).e).toBe(20);
});

test("directories and fd_readdir", async () => {
  const { inst } = await mk();
  const len = path(inst, 3000, "/d");
  expect(inst.wasi.path_create_directory(3, 3000, len)).toBe(0);
  expect(inst.wasi.path_create_directory(3, 3000, len)).toBe(20);
  expect(open(inst, "/d/f", 1).e).toBe(0);
  const o = open(inst, "/d", 2);
  expect(o.e).toBe(0);
  const { d, m } = mem(inst);
  expect(inst.wasi.fd_readdir(o.fd, 5000, 4096, 0n, 900)).toBe(0);
  const used = d.getUint32(900, true);
  const names = [],
    cookies = [];
  let off = 5000;
  while(off < 5000 + used) {
    cookies.push(Number(d.getBigUint64(off, true)));
    const nl = d.getUint32(off + 16, true);
    names.push(str(m.subarray(off + 24, off + 24 + nl)));
    off += 24 + nl;
  }
  expect(names).toEqual([".", "..", "f"]);
  expect(cookies).toEqual([1, 2, 3]);
  expect(inst.wasi.fd_readdir(o.fd, 5000, 30, 0n, 900)).toBe(0);
  expect(d.getUint32(900, true)).toBe(30);
});

test("path_rename: self is a no-op, dir rules, move", async () => {
  const { inst, vfs } = await mk({ init: { "/a": "x", "/d": { f: "1" }, "/e": {} } });
  const rn = (a, b) => {
    const la = path(inst, 3000, a),
      lb = path(inst, 3500, b);
    return inst.wasi.path_rename(3, 3000, la, 3, 3500, lb);
  };
  expect(rn("/a", "/a")).toBe(0); // assumption: POSIX no-op, not EINVAL
  expect(vfs.exists("/a")).toBe(true);
  expect(rn("/a", "/b")).toBe(0);
  expect(vfs.exists("/a")).toBe(false);
  expect(vfs.exists("/b")).toBe(true);
  expect(rn("/nope", "/z")).toBe(44);
  expect(rn("/e", "/d")).toBe(55); // onto a non-empty dir
  expect(rn("/b", "/d")).toBe(31); // file onto a dir
  expect(rn("/d", "/b")).toBe(54); // dir onto a file
  expect(rn("/d", "/d/sub")).toBe(28); // dir into itself
});

test(".. at root, symlink loop, readlink", async () => {
  const { inst, vfs } = await mk({ init: { "/tmp": {} } });
  const l1 = path(inst, 3000, "/tmp");
  expect(inst.wasi.path_filestat_get(3, 1, 3000, l1, 800)).toBe(0);
  const ino = mem(inst).d.getBigUint64(808, true);
  const l2 = path(inst, 3000, "/../tmp");
  expect(inst.wasi.path_filestat_get(3, 1, 3000, l2, 800)).toBe(0);
  expect(mem(inst).d.getBigUint64(808, true)).toBe(ino);
  vfs.symlink("/b", "/a");
  vfs.symlink("/a", "/b");
  const l3 = path(inst, 3000, "/a");
  expect(inst.wasi.path_filestat_get(3, 1, 3000, l3, 800)).toBe(32);
  put(inst, 3000, S("target"));
  const lp = path(inst, 3100, "/link");
  expect(inst.wasi.path_symlink(3000, 6, 3, 3100, lp)).toBe(0);
  expect(inst.wasi.path_readlink(3, 3100, lp, 3200, 32, 900)).toBe(0);
  const { d, m } = mem(inst);
  expect(d.getUint32(900, true)).toBe(6);
  expect(str(m.subarray(3200, 3206))).toBe("target");
});

test("fd_seek, fd_pread, sparse write", async () => {
  const { inst, vfs } = await mk({ init: { "/f": "hello" } });
  const o = open(inst, "/f");
  const { d } = mem(inst);
  expect(inst.wasi.fd_seek(o.fd, 0n, 2, 900)).toBe(0);
  expect(d.getBigUint64(900, true)).toBe(5n);
  expect(inst.wasi.fd_seek(o.fd, -4n, 1, 900)).toBe(0);
  expect(d.getBigUint64(900, true)).toBe(1n);
  d.setUint32(600, 1024, true);
  d.setUint32(604, 5, true);
  expect(inst.wasi.fd_pread(o.fd, 600, 1, 0n, 608)).toBe(0);
  expect(d.getUint32(608, true)).toBe(5);
  expect(inst.wasi.fd_seek(o.fd, 0n, 1, 900)).toBe(0);
  expect(d.getBigUint64(900, true)).toBe(1n);
  expect(readFd(inst, o.fd, 16).text).toBe("ello");
  expect(inst.wasi.fd_seek(o.fd, 8n, 0, 900)).toBe(0);
  writeFd(inst, o.fd, "X");
  const b = vfs.readFile("/f");
  expect(b.length).toBe(9);
  expect(Array.from(b.subarray(5, 8))).toEqual([0, 0, 0]);
  expect(b[8]).toBe(88);
  expect(inst.wasi.fd_seek(0, 0n, 0, 900)).toBe(70);
});

test("clock_time_get and random_get", async () => {
  const { inst } = await mk();
  const { d, m } = mem(inst);
  expect(inst.wasi.clock_time_get(1, 0n, 900)).toBe(0);
  const t1 = d.getBigUint64(900, true);
  expect(inst.wasi.clock_time_get(1, 0n, 900)).toBe(0);
  expect(d.getBigUint64(900, true) >= t1).toBe(true);
  expect(inst.wasi.clock_time_get(0, 0n, 900)).toBe(0);
  expect(d.getBigUint64(900, true) > 0n).toBe(true);
  expect(inst.wasi.clock_time_get(9, 0n, 900)).toBe(28);
  m.fill(0, 1024, 1100);
  expect(inst.wasi.random_get(1024, 76)).toBe(0);
  expect(m.subarray(1024, 1100).some(x => x !== 0)).toBe(true);
});

test("proc_exit and start()", async () => {
  const { inst } = await mk();
  let caught = null;
  try {
    inst.wasi.proc_exit(3);
  } catch(e) {
    caught = e;
  }
  expect(caught && caught.code).toBe(3);
  const host = createHost({ vfs: createVfs() });
  const sh = await host.spawn(exitModule(3), { args: ["sh"] });
  expect(sh.start()).toBe(3);
});

test("termios wire struct", async () => {
  const { inst } = await mk();
  const { d } = mem(inst);
  expect(inst.tty.tcgetattr(0, 4000)).toBe(0);
  expect(d.getUint32(4000, true)).toBe(0x0500);
  expect(d.getUint32(4004, true)).toBe(0x0005);
  expect(d.getUint32(4008, true)).toBe(0x00bf);
  expect(d.getUint32(4012, true)).toBe(0x803b);
  expect(d.getUint8(4016 + 0)).toBe(3);
  expect(d.getUint8(4016 + 2)).toBe(127);
  expect(d.getUint8(4016 + 4)).toBe(4);
  expect(d.getUint8(4016 + 6)).toBe(1);
  expect(inst.tty.tcgetattr(3, 4000)).toBe(59);
  expect(setLflag(inst, 0x803b & ~(2 | 8))).toBe(0);
  expect(inst.tty.tcgetattr(0, 4100)).toBe(0);
  expect(d.getUint32(4112, true)).toBe(0x8031);
  const nt = await mk({ tty: false });
  expect(nt.inst.tty.tcgetattr(0, 4000)).toBe(59);
  expect(nt.inst.tty.tcsetattr(0, 0, 4000)).toBe(59);
});

test("cooked line editing and echo", async () => {
  const { inst, echo } = await mk({ input: scriptedInput(["ab", new Uint8Array([127]), "c\n"]) });
  const r = readFd(inst, 0, 64);
  expect(r.e).toBe(0);
  expect(r.text).toBe("ac\n");
  expect(echo()).toBe("ab\b \bc\r\n");
});

test("Ctrl-D on an empty line is EOF", async () => {
  const { inst } = await mk({ input: scriptedInput(["\x04"]) });
  const r = readFd(inst, 0, 64);
  expect(r.e).toBe(0);
  expect(r.n).toBe(0);
  expect(readFd(inst, 0, 64).n).toBe(0);
});

test("Ctrl-C: cooked raises the flag, raw delivers the byte", async () => {
  const { inst } = await mk({ input: scriptedInput(["\x03"]) });
  expect(readFd(inst, 0, 64).e).toBe(27); // assumption: EINTR, flag left pending
  expect(inst.tty.interrupted()).toBe(1);
  expect(inst.tty.interrupted()).toBe(0);
  const raw = await mk({ input: scriptedInput(["\x03"]) });
  setLflag(raw.inst, 0);
  readFd(raw.inst, 0, 64); // drain the initial resize report
  const r = readFd(raw.inst, 0, 64);
  expect(r.e).toBe(0);
  expect(Array.from(r.bytes)).toEqual([3]);
  expect(raw.inst.tty.interrupted()).toBe(0);
});

test("resize report: raw delivers, cooked swallows", async () => {
  const { inst, host } = await mk({ input: scriptedInput([]) });
  setLflag(inst, 0);
  expect(readFd(inst, 0, 64).text).toBe("\x1b[8;24;80t");
  host.tty.resize(30, 100);
  expect(readFd(inst, 0, 64).text).toBe("\x1b[8;30;100t");
  const c = await mk({ input: scriptedInput(["ok\n"]) });
  c.host.tty.resize(30, 100);
  expect(readFd(c.inst, 0, 64).text).toBe("ok\n");
});

test("poll_oneoff: mixed fd 0 + clock, then clock only", async () => {
  const { inst } = await mk({ input: scriptedInput([20, "x"]) });
  setLflag(inst, 0); // raw: a bare 'x' is readable
  readFd(inst, 0, 64); // drain the initial resize report
  const { d } = mem(inst);
  const IN = 6000,
    OUT = 7000,
    N = 900;
  d.setBigUint64(IN, 1n, true);
  d.setUint8(IN + 8, 0);
  d.setUint32(IN + 16, 1, true);
  d.setBigUint64(IN + 24, 50000000n, true);
  d.setUint16(IN + 40, 0, true);
  d.setBigUint64(IN + 48, 2n, true);
  d.setUint8(IN + 56, 1);
  d.setUint32(IN + 64, 0, true);
  expect(inst.wasi.poll_oneoff(IN, OUT, 2, N)).toBe(0);
  expect(d.getUint32(N, true)).toBe(1);
  expect(d.getBigUint64(OUT, true)).toBe(2n);
  expect(d.getUint8(OUT + 10)).toBe(1);
  expect(d.getBigUint64(OUT + 16, true)).toBe(1n);
  d.setBigUint64(IN + 24, 30000000n, true);
  const t0 = performance.now();
  expect(inst.wasi.poll_oneoff(IN, OUT, 1, N)).toBe(0);
  expect(performance.now() - t0 >= 25).toBe(true);
  // 7.5.2 wins over the "0 events" line in 7.10: an expired clock is an event.
  expect(d.getUint32(N, true)).toBe(1);
  expect(d.getUint8(OUT + 10)).toBe(0);
  expect(d.getUint16(OUT + 8, true)).toBe(0);
});

test("non-tty instance: EOF stdin, exit code from start()", async () => {
  const { inst } = await mk({ tty: false });
  const r = readFd(inst, 0, 64);
  expect(r.e).toBe(0);
  expect(r.n).toBe(0);
  const host = createHost({ vfs: createVfs() });
  const p = await host.spawn(exitModule(7), {});
  expect(p.start()).toBe(7);
});

const hasSAB = typeof SharedArrayBuffer !== "undefined";
test.skipIf(!hasSAB)("ring in a Worker", async () => {
  const { writeFileSync, mkdtempSync } = await import("node:fs");
  const { tmpdir } = await import("node:os");
  const { join } = await import("node:path");
  const dir = mkdtempSync(join(tmpdir(), "wasi-host-"));
  const url = new URL("../web/wasi-host.js", import.meta.url).href;
  const file = join(dir, "ring-worker.js");
  writeFileSync(
    file,
    `import { ringInput } from '${url}';
self.onmessage = (ev) => {
  const inp = ringInput(ev.data.sab);
  const b = inp.read(16, ev.data.op === 'timeout' ? 20 : 2000);
  self.postMessage(b === null ? null : Array.from(b));
};`,
  );
  const worker = new Worker(file, { type: "module" });
  const sab = new SharedArrayBuffer(32 + 65536);
  const pusher = ringPusher(sab);
  const next = () => new Promise(res => worker.addEventListener("message", e => res(e.data), { once: true }));
  worker.postMessage({ sab, op: "timeout" });
  expect(await next()).toEqual([]);
  pusher.push("hi");
  worker.postMessage({ sab, op: "read" });
  expect(await next()).toEqual([104, 105]);
  pusher.close();
  worker.postMessage({ sab, op: "read" });
  expect(await next()).toBe(null);
  worker.terminate();
});
