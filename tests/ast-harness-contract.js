/* mock frontend for the --ast-harness confirm line: spawn, read stdout, JSON.parse, check the shape.
 *
 *   SHISH=build/harness-on/shish node tests/ast-harness-contract.js
 *
 * The script contains `rm -rf /`, so shish runs under bwrap with a read-only root
 * and the test is skipped without bwrap. Portable: node, bun, deno (node: compat), qjsm.
 */
import { spawnSync } from 'child_process';

const shish = process.env.SHISH || 'build/harness-on/shish';
const script = 'echo hello; rm -rf /';
let failed = 0;

const check = (ok, what) => {
  console.log(`${what}: ${ok ? 'OK' : 'FAIL'}`);
  if(!ok) failed++;
};

if(spawnSync('bwrap', ['--version']).status !== 0) {
  console.log('bwrap not found: skipped');
  process.exit(0);
}

const run = (answer, ...flags) => spawnSync('bwrap', ['--ro-bind', '/', '/', shish, '--ast-harness', ...flags, '-c', script], { input: answer, encoding: 'utf8' });

const r = run('n\n', '--json-mode');
const line = r.stdout.split('\n')[0];
let json;

check(line[0] === '\x1e', 'the confirm line starts with RS');
try {
  json = JSON.parse(line.slice(1));
} catch(e) {
  json = null;
}
check(json !== null, 'the rest of the line parses as JSON');
check(json?.harness === 'confirm', 'harness is "confirm"');
check(Array.isArray(json?.ast) && json.ast.length > 0, 'ast is a non-empty array');
check(json?.blocked?.length === 1, 'one blocked entry');
check(json?.blocked?.[0]?.command.includes('rm -rf /'), 'blocked[0].command contains rm -rf /');
check(typeof json?.blocked?.[0]?.reason === 'string' && json.blocked[0].reason.length > 0, 'blocked[0].reason is a text');
check(json?.script === 'echo hello; :', 'script is "echo hello; :"');
check(Object.keys(json ?? {}).join() === 'harness,ast,blocked,script', 'exactly these keys, in this order');
check(r.stdout.split('\n').length === 2 && r.stdout.endsWith('\n'), 'n: nothing but the confirm line on stdout');
check(r.status === 1, 'n: exit status 1');
check(r.stderr === '', '--json-mode: nothing on stderr');

const y = run('y\n', '--json-mode');
check(y.stdout.split('\n').slice(1).join('\n') === 'hello\n', 'y: runs the transformed script, prints hello');
check(y.status === 0, 'y: exit status 0');

process.exit(failed ? 1 : 0);
