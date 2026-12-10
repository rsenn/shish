/**
 * Pipe fds of web/wasi-host.js (doc/wasi-host.md 7.11): inst.addPipe, fd_read/fd_write/fd_close on a ring,
 * poll_oneoff over several rings with a bell.  bun:test, no real .wasm.
 */
import { test, expect } from "bun:test";
import { createHost, ringInput, ringOutput } from "../web/wasi-host.js";

const enc = new TextEncoder(),
  dec = new TextDecoder();
const ringSab = () => new SharedArrayBuffer(32 + 65536);
const bellSab = () => new SharedArrayBuffer(4);

async function mk() {
  const bellBuf = bellSab(),
    bell = new Int32Array(bellBuf);
  const host = createHost({ bell });
  const inst = await host.spawn(null, {});
  return { inst, bell, bellBuf };
}
const mem = i => ({ m: new Uint8Array(i.memory.buffer), d: new DataView(i.memory.buffer) });
function readFd(i, fd, max = 64) {
  const { m, d } = mem(i);
  d.setUint32(600, 1024, true);
  d.setUint32(604, max, true);
  const e = i.wasi.fd_read(fd, 600, 1, 608);
  const n = d.getUint32(608, true);
  return { e, n, text: dec.decode(m.subarray(1024, 1024 + n)) };
}
function writeFd(i, fd, text) {
  const { m, d } = mem(i);
  const b = enc.encode(text);
  m.set(b, 2048);
  d.setUint32(600, 2048, true);
  d.setUint32(604, b.length, true);
  const e = i.wasi.fd_write(fd, 600, 1, 608);
  return { e, n: d.getUint32(608, true) };
}
/* subs: [{ fd, user }] for fd reads, then { clockMs } */
function poll(i, subs, clockMs) {
  const { d } = mem(i);
  const IN = 6000,
    OUT = 7000,
    N = 900;
  let k = 0;
  for(const s of subs) {
    const p = IN + k++ * 48;
    d.setBigUint64(p, BigInt(s.user), true);
    d.setUint8(p + 8, 1);
    d.setUint32(p + 16, s.fd, true);
  }
  const p = IN + k++ * 48;
  d.setBigUint64(p, 99n, true);
  d.setUint8(p + 8, 0);
  d.setUint32(p + 16, 1, true);
  d.setBigUint64(p + 24, BigInt(clockMs) * 1000000n, true);
  d.setUint16(p + 40, 0, true);
  const e = i.wasi.poll_oneoff(IN, OUT, k, N);
  const n = d.getUint32(N, true);
  const ev = [];
  for(let j = 0; j < n; j++) {
    const q = OUT + j * 32;
    ev.push({ user: Number(d.getBigUint64(q, true)), error: d.getUint16(q + 8, true), type: d.getUint8(q + 10), nbytes: Number(d.getBigUint64(q + 16, true)) });
  }
  return { e, ev };
}
function later(bell, sab, delay, text, close = false) {
  const w = new Worker(new URL("./wasi-host-pipe-worker.js", import.meta.url), { type: "module" });
  const done = new Promise(res => (w.onmessage = () => res(w.terminate())));
  w.postMessage({ sab, bell: bell.buffer, delay, text, close });
  return done;
}

test("pipe: read gets EAGAIN when empty, data, then EOF after close", async () => {
  const { inst, bell } = await mk();
  const sab = ringSab();
  const w = ringOutput(sab, bell);
  const fd = inst.addPipe({ read: ringInput(sab) });
  expect(fd).toBe(4);
  inst.wasi.fd_fdstat_set_flags(fd, 4); /* NONBLOCK */
  expect(readFd(inst, fd).e).toBe(6);
  w("hello");
  const r = readFd(inst, fd);
  expect([r.e, r.text]).toEqual([0, "hello"]);
  w.close();
  const eof = readFd(inst, fd);
  expect([eof.e, eof.n]).toEqual([0, 0]);
});

test("pipe: write reaches the other end, EPIPE after the reader closed, fd_close is EOF", async () => {
  const { inst } = await mk();
  const sab = ringSab();
  const rd = ringInput(sab);
  const fd = inst.addPipe({ write: ringOutput(sab) });
  expect(writeFd(inst, fd, "abc")).toEqual({ e: 0, n: 3 });
  expect(dec.decode(rd.read(16, 0))).toBe("abc");
  rd.close();
  expect(writeFd(inst, fd, "x").e).toBe(64); /* EPIPE */

  const sab2 = ringSab();
  const rd2 = ringInput(sab2);
  const fd2 = inst.addPipe({ write: ringOutput(sab2) });
  expect(inst.wasi.fd_close(fd2)).toBe(0);
  expect(rd2.read(16, 0)).toBeNull();
});

test("pipe: wrong direction is EBADF, seek is ESPIPE, fdstat is unknown type without seek rights", async () => {
  const { inst } = await mk();
  const fd = inst.addPipe({ read: ringInput(ringSab()) });
  expect(writeFd(inst, fd, "x").e).toBe(8);
  expect(inst.wasi.fd_seek(fd, 0n, 0, 700)).toBe(70);
  const { d } = mem(inst);
  expect(inst.wasi.fd_fdstat_get(fd, 800)).toBe(0);
  expect(d.getUint8(800)).toBe(0);
  expect(d.getBigUint64(808, true) & ((1n << 2n) | (1n << 5n))).toBe(0n);
});

test("a read end without a bell is refused", async () => {
  const inst = await createHost().spawn(null, {});
  expect(() => inst.addPipe({ read: ringInput(ringSab()) })).toThrow(/bell/);
});

test("poll_oneoff: a Worker writing into the second of two rings wakes the wait", async () => {
  const { inst, bell } = await mk();
  const a = ringSab(),
    b = ringSab();
  const fa = inst.addPipe({ read: ringInput(a) }),
    fb = inst.addPipe({ read: ringInput(b) });
  const done = later(bell, b, 80, "ping");
  const t0 = performance.now();
  const { e, ev } = poll(inst, [{ fd: fa, user: 1 }, { fd: fb, user: 2 }], 3000);
  const dt = performance.now() - t0;
  expect(e).toBe(0);
  expect(ev).toEqual([{ user: 2, error: 0, type: 1, nbytes: 4 }]);
  expect(dt).toBeGreaterThan(60);
  expect(dt).toBeLessThan(1500);
  expect(readFd(inst, fb).text).toBe("ping");
  await done;
});

test("poll_oneoff: the clock wins when no ring gets data; EOF is a ready read of 0 bytes", async () => {
  const { inst, bell } = await mk();
  const a = ringSab();
  const fa = inst.addPipe({ read: ringInput(a) });
  const r = poll(inst, [{ fd: fa, user: 1 }], 60);
  expect(r.ev).toEqual([{ user: 99, error: 0, type: 0, nbytes: 0 }]);
  const done = later(bell, a, 40, "", true);
  const r2 = poll(inst, [{ fd: fa, user: 1 }], 3000);
  expect(r2.ev).toEqual([{ user: 1, error: 0, type: 1, nbytes: 0 }]);
  await done;
});
