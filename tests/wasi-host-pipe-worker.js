/* worker for tests/wasi-host-pipe.test.js: writes text into a ring after a delay, then ends it or not */
import { ringOutput } from "../web/wasi-host.js";

self.onmessage = ev => {
  const { sab, bell, delay, text, close } = ev.data;
  const write = ringOutput(sab, new Int32Array(bell));
  setTimeout(() => {
    write(text);
    if(close) write.close();
    self.postMessage("done");
  }, delay);
};
