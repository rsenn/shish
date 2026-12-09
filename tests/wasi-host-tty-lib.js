// helpers for the interactive tests: tests/wasi-host-tty.test.js and tests/web-tty.test.js
//   session(keys)       scripted keys, no Worker
//   live(steps)         a Worker, keys and resizes pushed through the rings like the web page does
//   screen(text)        what a terminal shows after the bytes in text
import { existsSync } from "node:fs";
import { createVfs, createHost, scriptedInput, ringPusher, ringDrain } from "../web/wasi-host.js";

export const wasmPath = new URL("../build/wasi-tty/shish-web.wasm", import.meta.url).pathname;
export const have = existsSync(wasmPath);
export const mod = have ? await WebAssembly.compile(await Bun.file(wasmPath).bytes()) : null;

export const PS1 = "$ ";
const dec = new TextDecoder();

export async function session(keys, { init = {}, rows = 24, cols = 80 } = {}) {
  let text = "";
  const out = b => (text += dec.decode(b, { stream: true }));
  const host = createHost({ vfs: createVfs(init), input: scriptedInput(keys), onStdout: out, onStderr: out, size: { rows, cols } });
  const inst = await host.spawn(mod, { args: ["shish", "-i"], env: { PS1 }, tty: true });
  const rc = inst.start();
  return { rc, text, screen: screen(text, { rows, cols }) };
}

/* steps: [delayMs, "keys" | { resize: [rows, cols] }] */
export async function live(steps, { rows = 24, cols = 80, init = {} } = {}) {
  const sabIn = new SharedArrayBuffer(32 + 65536),
    sabOut = new SharedArrayBuffer(32 + 65536);
  const push = ringPusher(sabIn);
  let text = "";
  const drain = ringDrain(sabOut, b => (text += dec.decode(b, { stream: true })));
  const worker = new Worker(new URL("./wasi-host-tty-worker.js", import.meta.url), { type: "module" });
  const done = new Promise(res => (worker.onmessage = e => res(e.data.rc)));
  worker.postMessage({ sabIn, sabOut, wasm: await Bun.file(wasmPath).bytes(), rows, cols, init, env: { PS1 } });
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
  return { rc, text, screen: screen(text, { rows, cols }) };
}

/* a small terminal: printable bytes, CR LF BS, and the CSI sequences A B C D G H J K (m, h, l ignored).
 * returns the rows with trailing blanks cut, empty rows at the end dropped */
export function screen(text, { rows = 24, cols = 80 } = {}) {
  const g = Array.from({ length: rows }, () => Array(cols).fill(" "));
  let r = 0,
    c = 0;
  const scroll = () => {
    g.shift();
    g.push(Array(cols).fill(" "));
  };
  const down = () => (r === rows - 1 ? scroll() : r++);
  const s = [...text];
  for(let i = 0; i < s.length; i++) {
    const ch = s[i];
    if(ch === "\x1b" && s[i + 1] === "[") {
      let j = i + 2,
        arg = "";
      while(j < s.length && /[0-9;?]/.test(s[j])) arg += s[j++];
      const f = s[j],
        n = parseInt(arg, 10);
      const k = isNaN(n) ? 1 : n;
      switch(f) {
        case "A": r = Math.max(0, r - k); break;
        case "B": r = Math.min(rows - 1, r + k); break;
        case "C": c = Math.min(cols - 1, c + k); break;
        case "D": c = Math.max(0, c - Math.max(k, 1)); break;
        case "G": c = Math.max(0, Math.min(cols - 1, (isNaN(n) ? 1 : n) - 1)); break;
        case "H": {
          const [a, b] = arg.split(";");
          r = Math.min(rows - 1, (parseInt(a, 10) || 1) - 1);
          c = Math.min(cols - 1, (parseInt(b, 10) || 1) - 1);
          break;
        }
        case "J": if(arg === "2") for(const row of g) row.fill(" "); else { g[r].fill(" ", c); for(let y = r + 1; y < rows; y++) g[y].fill(" "); } break;
        case "K": if(arg === "1") g[r].fill(" ", 0, c + 1); else if(arg === "2") g[r].fill(" "); else g[r].fill(" ", c); break;
        default: break;
      }
      i = j;
    } else if(ch === "\r") c = 0;
    else if(ch === "\n") down();
    else if(ch === "\b") c = Math.max(0, c - 1);
    else if(ch >= " ") {
      if(c === cols) {
        c = 0;
        down();
      }
      g[r][c++] = ch;
    }
  }
  const lines = g.map(row => row.join("").replace(/ +$/, ""));
  while(lines.length && lines[lines.length - 1] === "") lines.pop();
  return lines;
}
