// tests for the shutil emscripten module (BUILD_SHUTIL_WASM + BUILD_AST_HARNESS)
//
//   node tests/shutil.js [path/to/shutil.js]    default build/emscripten-shutil/shutil.js
//
// SHISH=/path/to/shish (built with BUILD_AST_HARNESS) adds the comparison of shutil_check()
// with the line `shish --ast-harness --json-mode -c` prints; the blocked command sits in a
// function that is never called and stdin is "n", so nothing destructive can run.
const path = require('path');
const { spawnSync } = require('child_process');
const createShutil = require(path.resolve(process.argv[2] || path.join(__dirname, '../build/emscripten-shutil/shutil.js')));

let fails = 0;
function check(name, ok, detail) {
  console.log(`${name}: ${ok ? 'OK' : 'FAIL'}`);
  if (!ok) {
    fails++;
    if (detail !== undefined) console.log('  ', detail);
  }
}
const eq = (name, got, want) => check(name, JSON.stringify(got) === JSON.stringify(want), { got, want });

createShutil({ print() {}, printErr() {} }).then(M => {
  const w = {
    format: M.cwrap('shutil_format', 'number', ['string']),
    ast: M.cwrap('shutil_parse_ast', 'number', ['string', 'number']),
    check: M.cwrap('shutil_check', 'number', ['string', 'string']),
    error: M.cwrap('shutil_error', 'number', []),
    free: M.cwrap('shutil_free', null, ['number']),
  };
  const str = p => (p ? M.UTF8ToString(p) : null);
  const take = p => { const s = str(p); if (p) w.free(p); return s; };
  const error = () => { const p = w.error(); return p ? JSON.parse(str(p)) : null; };
  // length-based call: copy the bytes, keep embedded NULs
  const withBytes = (bytes, fn) => {
    const p = M._malloc(bytes.length + 1);
    M.HEAPU8.set(bytes, p);
    M.HEAPU8[p + bytes.length] = 0;
    try { return fn(p, bytes.length); } finally { M._free(p); }
  };

  // 1. shutil_error
  eq('error is 0 before any failure', error(), null);
  eq('fi alone: format fails', w.format('fi'), 0);
  eq('fi alone: line, column, message', error(), { message: 'unexpected token fi', line: 1, column: 3 });
  eq('missing then: message names the expected token', (w.format('echo a\nif true\n'), error()),
     { message: "unexpected token EOF, expecting 'then'", line: 3, column: 1 });
  eq('parse_ast reports the same error', (w.ast('fi', 0), error()), { message: 'unexpected token fi', line: 1, column: 3 });
  eq('a good call resets the error', (take(w.format('echo hi')), error()), null);
  check('error with a stray paren is valid JSON', (() => { w.format('echo a; ) '); const e = error(); return e && typeof e.message === 'string' && e.line === 1; })());
  eq('check on a syntax error returns 0 and sets the error', [w.check('fi', 0), error().line], [0, 1]);

  eq('a list ending badly inside backquotes is an error', [w.format('echo `a; )`'), error().message], [0, 'unexpected token )']);
  // errors inside backquotes and after a here-document operator leave nothing behind
  for (const src of ['\n\necho `if`', 'echo `for`', 'fi', 'cat <<E $(fi)\nx\nE\n']) eq(`fails: ${JSON.stringify(src)}`, w.format(src), 0);
  eq('the next error has its own line', (w.format('a; )'), error().line), 1);
  eq('the next script is formatted', take(w.format('cat <<E\n`echo y`\nE')), 'cat <<E\n`echo y`\nE\n');

  // 2. parse_ast without a temp file
  for (const mode of [0, 1, 2, 3]) {
    for (const src of ['echo a | tr a b; ls && pwd', 'cat <<EOF\nhi $x\nEOF\n', 'case $x in a) echo 1;; *) echo 2;; esac', 'echo $(date +%s) `id`']) {
      const out = take(w.ast(src, mode));
      let ok = false;
      try { const j = JSON.parse(out); ok = Array.isArray(j) && j.length > 0 && out.endsWith('\n'); } catch (e) {}
      check(`ast loc_mode ${mode}: ${JSON.stringify(src).slice(0, 40)}`, ok, out);
    }
  }
  check('two ast calls in a row are identical', take(w.ast('echo a', 3)) === take(w.ast('echo a', 3)));
  eq('empty script: no output, no error', [take(w.ast('', 0)), error()], ['', null]);
  const fields = mode => (j => [j.includes('"loc"'), j.includes('"range"')])(take(w.ast('echo a', mode)));
  eq('loc_mode 0 has neither loc nor range', fields(0), [false, false]);
  eq('loc_mode 1 has loc, no range', fields(1), [true, false]);
  eq('loc_mode 2 has range, no loc', fields(2), [false, true]);
  eq('loc_mode 3 has both', fields(3), [true, true]);

  // 3. shutil_check
  const v = JSON.parse(take(w.check('echo hi; rm -rf /', 0)));
  eq('rm -rf / : key order', Object.keys(v), ['harness', 'ast', 'blocked', 'script']);
  eq('rm -rf / : harness confirm', v.harness, 'confirm');
  eq('rm -rf / : one blocked', v.blocked, [{ command: 'rm -rf /', reason: 'recursive flag on root' }]);
  eq('rm -rf / : script', v.script, 'echo hi; :');
  eq('echo hi: nothing blocked', (j => [Object.keys(j), j.harness])(JSON.parse(take(w.check('echo hi', 0)))), [['harness', 'ast'], 'ok']);
  eq('empty script is ok with an empty ast', take(w.check('', 0)), '{"harness":"ok","ast":[]}');
  eq('empty policy string = built-in rule', JSON.parse(take(w.check('rm -r /*', ''))).blocked.length, 1);
  eq('non-empty policy fails closed', [w.check('echo hi', '# policy 1\n'), error().message], [0, 'policy not supported']);

  if (process.env.SHISH) {
    for (const src of ['f() { rm -rf /; }; echo hello', 'echo hi']) {
      const r = spawnSync(process.env.SHISH, ['--ast-harness', '--json-mode', '-c', src], { input: 'n\n', encoding: 'utf8' });
      const line = r.stdout.split('\n')[0].replace(/\x1e/g, '');
      if (src === 'echo hi') eq('native runs the script, no confirm line, when nothing is blocked', line, 'hi');
      else eq('shutil_check equals the native confirm line', take(w.check(src, 0)), line);
    }
  }

  // 4. length-based variants
  const enc = s => new TextEncoder().encode(s);
  const n = {
    format: M.cwrap('shutil_format_n', 'number', ['number', 'number']),
    ast: M.cwrap('shutil_parse_ast_n', 'number', ['number', 'number', 'number']),
    check: M.cwrap('shutil_check_n', 'number', ['number', 'number', 'number', 'number']),
  };
  const src = 'echo a\0echo b';
  eq('NUL version stops at the NUL', take(w.format(src)), 'echo a\n');
  eq('format_n keeps the bytes after an embedded NUL', withBytes(enc('echo a;echo b'), (p, l) => take(n.format(p, l))), 'echo a; echo b\n');
  eq('format_n on a prefix only reads len bytes', withBytes(enc('echo a; fi'), (p, l) => take(n.format(p, 6))), 'echo a\n');
  eq('parse_ast_n equals parse_ast', withBytes(enc('echo $x'), (p, l) => take(n.ast(p, l, 3))), take(w.ast('echo $x', 3)));
  eq('check_n equals check', withBytes(enc('echo hi; rm -rf /'), (p, l) => take(n.check(p, l, 0, 0))), take(w.check('echo hi; rm -rf /', 0)));
  eq('format_n syntax error reports position', withBytes(enc('fi'), (p, l) => [n.format(p, l), error().column]), [0, 3]);
  eq('check_n with the NUL in a string argument', withBytes(enc('echo "a\0b"'), (p, l) => JSON.parse(take(n.check(p, l, 0, 0))).harness), 'ok');

  console.log(fails ? `${fails} FAILED` : 'all passed');
  process.exit(fails ? 1 : 0);
});
