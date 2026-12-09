/* shish live shell: the worker runs the wasm, the page owns the terminal.
 * The page posts {sabIn, sabOut, rows, cols}; this worker replies
 * (+ snap, a saved VFS snapshot or null), replies {type: 'ready'} once the
 * shell is about to run, {type: 'persist', snap} at each prompt and on exit
 * when files changed, and {type: 'exit', code} when it returns. Blocking reads on the input ring are fine here. */
import { createVfs, createHost, ringInput, ringOutput } from './wasi-host.js';

const FILES = {
  '/etc/motd': 'Welcome to shish, running as WebAssembly in a Worker.\nTry: echo $((6*7)), ls /examples, sh /examples/fizz.sh\n',
  '/home/user': {},
  '/examples': {
    'hello.sh': '#!/bin/sh\nname=${1:-world}\necho "hello, $name"\n',
    'fizz.sh': 'i=1\nwhile [ $i -le 15 ]; do\n  if [ $((i % 15)) -eq 0 ]; then echo FizzBuzz\n  elif [ $((i % 3)) -eq 0 ]; then echo Fizz\n  elif [ $((i % 5)) -eq 0 ]; then echo Buzz\n  else echo $i; fi\n  i=$((i + 1))\ndone\n',
  },
};

self.onmessage = async ev => {
  const { sabIn, sabOut, rows, cols, snap } = ev.data;
  try {
    const out = ringOutput(sabOut);
    const vfs = createVfs(FILES);
    /* after the seed, so the saved files win */
    if(snap) vfs.restore(snap);
    const host = createHost({
      vfs,
      input: ringInput(sabIn),
      onStdout: out,
      onStderr: out,
      size: { rows, cols },
      onPersist: s => self.postMessage({ type: 'persist', snap: s }),
    });
    const res = await fetch(new URL('./shish-web.wasm', import.meta.url));
    if(!res.ok) throw new Error('shish-web.wasm: HTTP ' + res.status);
    const mod = await WebAssembly.compile(await res.arrayBuffer());
    const inst = await host.spawn(mod, { args: ['shish', '-i'], env: { HOME: '/home/user', PWD: '/home/user', TERM: 'xterm-256color' }, tty: true });
    self.postMessage({ type: 'ready' });
    self.postMessage({ type: 'exit', code: inst.start() });
  } catch(e) {
    self.postMessage({ type: 'error', message: String((e && e.stack) || e) });
  }
};
