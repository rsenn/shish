// tests for shish-reactor.wasm (BUILD_HARNESS_REACTOR, WASI preview1 reactor)
//
//   node tests/harness-reactor.js [path/to/shish-reactor.wasm]    default build/wasi/shish-reactor.wasm
//   bun  tests/harness-reactor.js
//
// fd 1/2 of the instance are captured per call. /tmp is preopened for `cd`.
const fs = require('fs');
const os = require('os');
const path = require('path');
const { WASI } = require('node:wasi');

const file = path.resolve(process.argv[2] || path.join(__dirname, '../build/wasi/shish-reactor.wasm'));
const SYNTAX = 256, REJECTED = 257, POLICY = 258;
let fails = 0;
const eq = (name, got, want) => {
  const ok = JSON.stringify(got) === JSON.stringify(want);
  console.log(`${name}: ${ok ? 'OK' : 'FAIL'}`);
  if (!ok) { fails++; console.log('  ', { got, want }); }
};

async function open() {
  // fd 1/2 are captured by wrapping fd_write: Bun's WASI ignores the stdout/stderr options
  const wasi = new WASI({ version: 'preview1', args: ['shish'], env: {}, preopens: { '/tmp': os.tmpdir() } });
  const chunks = { 1: [], 2: [] };
  let memory;
  const imports = { ...wasi.wasiImport };
  imports.fd_write = (fd, iovs, n, nwritten) => {
    if(fd !== 1 && fd !== 2) return wasi.wasiImport.fd_write(fd, iovs, n, nwritten);
    const dv = new DataView(memory.buffer);
    let total = 0;
    for(let i = 0; i < n; i++) {
      const p = dv.getUint32(iovs + i * 8, true), l = dv.getUint32(iovs + i * 8 + 4, true);
      chunks[fd].push(Buffer.from(new Uint8Array(memory.buffer, p, l)));
      total += l;
    }
    dv.setUint32(nwritten, total, true);
    return 0;
  };
  const { instance } = await WebAssembly.instantiate(fs.readFileSync(file), { wasi_snapshot_preview1: imports });
  memory = instance.exports.memory;
  // Bun's WASI has no initialize(): start() on a stand-in whose _start is _initialize binds the memory the same way
  if(wasi.initialize) wasi.initialize(instance);
  else wasi.start({ exports: { memory, _start: instance.exports._initialize } });
  const x = instance.exports;
  const enc = new TextEncoder(), dec = new TextDecoder();
  const put = s => { const b = enc.encode(s); const p = x.malloc(b.length + 1); new Uint8Array(x.memory.buffer).set(b, p); return [p, b.length]; };
  const str = p => {
    if (!p) return null;
    const m = new Uint8Array(x.memory.buffer);
    let e = p;
    while (m[e]) e++;
    return dec.decode(m.subarray(p, e));
  };
  const take = p => { const s = str(p); if (p) x.shutil_free(p); return s; };
  const drain = fd => { const s = Buffer.concat(chunks[fd]).toString('utf8'); chunks[fd] = []; return s; };
  const sh = {
    exports: x,
    run(script, policy) {
      const [p, n] = put(script), [q, m] = policy == null ? [0, 0] : put(policy);
      const code = x.harness_eval(p, n, q, m);
      x.free(p); if (q) x.free(q);
      return { code, stdout: drain(1), stderr: drain(2) };
    },
    getenv(name) { const [p, n] = put(name); const v = take(x.harness_getenv(p, n)); x.free(p); return v; },
    cwd() { return take(x.harness_cwd()); },
    error() { return JSON.parse(str(x.shutil_error()) ?? 'null'); },
    check(script) { const [p, n] = put(script); const v = take(x.shutil_check_n(p, n, 0, 0)); x.free(p); return v; },
    close() {},
  };
  return sh;
}

(async () => {
  const sh = await open();
  eq('no _start export in a reactor', [typeof sh.exports._start, typeof sh.exports._initialize], ['undefined', 'function']);

  // state persists between calls
  eq('assignment and cd run', (r => [r.code, r.stdout])(sh.run('FOO=1; cd /tmp')), [0, '']);
  eq('variable and cwd survive into the next call', (r => [r.code, r.stdout])(sh.run('echo $FOO; pwd')), [0, '1\n/tmp\n']);
  eq('harness_getenv reads a shell variable', sh.getenv('FOO'), '1');
  eq('harness_getenv of an unset name is 0', sh.getenv('NO_SUCH_VAR'), null);
  eq('harness_cwd', sh.cwd(), '/tmp');
  eq('a function defined in one call runs in the next', (sh.run('f() { echo in-f $1; }'), sh.run('f x').stdout), 'in-f x\n');

  // exit status, exit builtin ends only the call
  eq('exit status is returned', sh.run('false').code, 1);
  eq('exit N ends the call with N, the instance lives', [sh.run('exit 7').code, sh.run('echo alive').stdout], [7, 'alive\n']);
  eq('exit inside a function inside a loop', [sh.run('g() { exit 5; }; for i in 1 2; do g; done').code, sh.run('echo $FOO').stdout], [5, '1\n']);

  // the gate: a blocked rm is neutralised, the rest runs
  const r = sh.run('echo before; rm -rf /; echo after');
  eq('blocked command is neutralised to ":" and the rest runs', [r.code, r.stdout], [0, 'before\nafter\n']);
  eq('check agrees on what is blocked', JSON.parse(sh.check('echo before; rm -rf /; echo after')).blocked.length, 1);

  // reject mode runs nothing
  eq('mode reject: blocked script runs nothing', [sh.run('echo ran; rm -rf /', 'mode reject\n'), sh.error().message],
     [{ code: REJECTED, stdout: '', stderr: '' }, 'blocked by policy']);
  eq('mode reject: a script with nothing blocked still runs', sh.run('echo ok', '# policy 1\nmode reject\n').stdout, 'ok\n');
  eq('an allowlist directive is refused, nothing runs', [sh.run('echo ran', 'command echo\n'), sh.error().message],
     [{ code: POLICY, stdout: '', stderr: '' }, 'policy not supported']);
  eq('mode with trailing garbage is refused', sh.run('echo ran', 'mode rejectx\n').code, POLICY);

  // syntax error: no exit, details through shutil_error, next call fine
  eq('syntax error returns SYNTAX, nothing runs', (r => [r.code, r.stdout])(sh.run('echo ran; fi')), [SYNTAX, '']);
  eq('syntax error details', sh.error(), { message: 'unexpected token fi', line: 1, column: 13 });
  for (const src of ['echo ran `if`', 'echo ran `a; )`', 'fi']) eq(`${src} is SYNTAX`, sh.run(src).code, SYNTAX);
  eq('the instance survives a syntax error, state intact', (r => [r.code, r.stdout])(sh.run('echo $FOO')), [0, '1\n']);
  eq('a syntax error inside eval ends only the call (as in shish), the instance lives', [sh.run('eval "fi"; echo after').stdout, sh.run('echo alive').stdout], ['', 'alive\n']);
  eq('a good call clears the error', (sh.run('true'), sh.error()), null);

  // parse and format still work in the same instance
  eq('shutil_check_n on the reactor', JSON.parse(sh.check('echo hi')).harness, 'ok');

  sh.close();

  // a fresh instance has none of that state
  const sh2 = await open();
  eq('a second instance starts clean', sh2.run('echo "[$FOO]"').stdout, '[]\n');
  sh2.close();

  console.log(fails ? `${fails} FAILED` : 'all passed');
  process.exit(fails ? 1 : 0);
})();
