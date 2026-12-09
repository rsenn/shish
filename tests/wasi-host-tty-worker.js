/* worker for tests/wasi-host-tty.test.js: shish-web.wasm blocks inside the wasm, so the keys
 * come from the test (main thread) through the rings, like the web page does */
import { createVfs, createHost, ringInput, ringOutput } from "../web/wasi-host.js";

self.onmessage = async ev => {
  const { sabIn, sabOut, wasm, rows, cols, init, env } = ev.data;
  const out = ringOutput(sabOut);
  const host = createHost({ vfs: createVfs(init), input: ringInput(sabIn), onStdout: out, onStderr: out, size: { rows, cols } });
  const inst = await host.spawn(await WebAssembly.compile(wasm), { args: ["shish", "-i"], env, tty: true });
  let rc;
  try {
    rc = inst.start();
  } catch(e) {
    rc = "EXC " + e.message;
  }
  self.postMessage({ rc });
};
