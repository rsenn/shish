// fetch/curl/wget/wput and tar in the web build, driven through web/wasi-host.js with a stub transport.
// Run: node tests/wasi-fetch.mjs [build/wasi-tty/shish-web.wasm]
import { createVfs, createHost } from '../web/wasi-host.js';
import fs from 'fs';

const wasm = process.argv[2] || new URL('../build/wasi-tty/shish-web.wasm', import.meta.url).pathname;
const mod = await WebAssembly.compile(fs.readFileSync(wasm));
const dec = new TextDecoder(), enc = new TextEncoder();
let failed = 0;

async function run(script) {
  let out = '';
  const log = [];
  const host = createHost({
    vfs: createVfs({ '/up.txt': 'payload' }),
    onStdout: b => (out += dec.decode(b)),
    onStderr: b => (out += dec.decode(b)),
    fetch: (m, u, h, b) => {
      log.push([m, u, h.map(x => x.join(':')).join(','), b ? dec.decode(b) : null]);
      const ranged = h.some(x => x[0] === 'Range');
      if(ranged && u.endsWith('/part')) return { status: 206, head: '', body: enc.encode('DEF') };
      if(ranged && u.endsWith('/done')) return { status: 416, head: '', body: new Uint8Array() };
      if(u.endsWith('/404')) return { status: 404, head: '', body: new Uint8Array() };
      if(u.endsWith('/down')) return null;
      return { status: 200, head: 'content-type: text/plain\r\n', body: enc.encode('hello body\n') };
    },
  });
  const inst = await host.spawn(mod, { args: ['shish', '-c', script], env: { HOME: '/', PWD: '/' } });
  const code = inst.start();
  return { out, log, code };
}

function check(ok, what, got) {
  if(!ok && got !== undefined) console.log(JSON.stringify(got));
  console.log(what + ': ' + (ok ? 'OK' : 'FAIL'));
  if(!ok) failed++;
}

let r = await run('fetch http://h/a; fetch -i http://h/a');
check(r.out === 'hello body\nHTTP 200\r\ncontent-type: text/plain\r\n\r\nhello body\n', 'GET body and -i headers', r.out);

r = await run('curl -d @/up.txt -H "X-A: b" http://h/p; wput /up.txt http://h/u/x; fetch -T /up.txt -X POST http://h/q');
check(r.log.map(l => l.join('|')).join(' ') === 'POST|http://h/p|X-A:b|payload PUT|http://h/u/x||payload POST|http://h/q||payload', 'POST, PUT, -H and -T -X');

r = await run('wget http://h/dir/f.tar?x=1; cat f.tar; wget http://h/; cat index.html; wget -O - http://h/z; curl -o /g http://h/z; cat /g');
check(r.out === 'hello body\nhello body\nhello body\nhello body\n', 'wget names the file from the URL; -O - and curl -o', r.out);

r = await run('fetch -f http://h/404; echo $?; fetch http://h/down; echo $?');
check(/HTTP 404\n22\n.*CORS\n1\n/s.test(r.out), 'HTTP error with -f is 22, network error is 1', r.out);

r = await run('mkdir /d; echo hi >/d/f; tar -cf - d | fetch -T - http://h/up; tar -cf /x.tar d && mkdir /e && tar -xf /x.tar -C /e && cat /e/d/f');
check(r.out.endsWith('hi\n') && r.log[0][3].startsWith('d/') && r.log[0][3].includes('hi'), 'tar create (stdout and file), extract, pipe into fetch -T -', r.out);

r = await run("printf abc >/f; wget -c -O /f http://h/part; cat /f; printf abc >/g; fetch -r -o /g http://h/other; cat /g; printf abc >/k; curl -C - -o /k http://h/done; echo st=$?; printf abcdef >/m; curl -C 2 -o /m http://h/part; cat /m");
check(/^abcDEFhello body\n.*curl: \/k: already complete\nst=0\nabcdefDEF$/s.test(r.out) && r.log.map(l => l[2]).join(' ') === 'Range:bytes=3- Range:bytes=3- Range:bytes=3- Range:bytes=2-', 'resume: -c/-r/-C send Range, 206 appends, 200 restarts, 416 is done', r.out);

r = await run('mkdir /d; echo hi >/d/f; tar -cf /x.tar /d; tar -tvf /x.tar');
check(/drwxr-xr-x 0\/0 +0 .* d\/\n-rw-r--r-- 0\/0 +3 .* d\/f\n/.test(r.out), 'tar -tv shows 0755/0644, not all dashes, for files made in the VFS', r.out);

process.exit(failed ? 1 : 0);
