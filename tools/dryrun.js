#!/usr/bin/env qjsm
/* dryrun.js: what would these shell tool calls change? runs them in shish.wasm over a
 * copy-on-write view of one directory; the directory itself is never written.
 * qjsm only (modules 'vfs', 'fs'), see HELP. */
import * as fs from 'fs';
import { createSandbox } from './dryrun/run.js';

const HELP = `usage: dryrun.js [-C DIR] [--wasm FILE] [--timeout SECONDS] [-c SCRIPT]... [FILE]...
  -C DIR       the directory the calls work in (default: .)
  --wasm FILE  shish.wasm (default: $SHISH_WASM, else build/wasm32-unknown-wasi/shish.wasm)
  --timeout N  seconds a call may run (default: 10)
  -c SCRIPT    one call; FILE is one call too, in the order given
  without -c and FILE, stdin has one call per line: {"command":...} or {"input":{"command":...}}

one JSON line per call: {call, status, reasons, exit, stdout, stderr, changes}
status "unknown": something did not run, the changes may be incomplete
changes: write(content) edit(edits) binary(base64) mkdir symlink(target) delete(type)
`;

function commandOf(line) {
  const j = JSON.parse(line);
  const c = typeof j == 'string' ? j : (j.command ?? j.input?.command);
  if(typeof c != 'string') throw new Error('no command in: ' + line);
  return c;
}

function main(args) {
  let dir = '.',
    wasm = process.env.SHISH_WASM,
    timeout = 10;
  const calls = [];
  while(args.length) {
    const a = args.shift();
    if(a == '-h' || a == '--help') return console.log(HELP.trimEnd());
    if(a == '-C') dir = args.shift();
    else if(a == '--wasm') wasm = args.shift();
    else if(a == '--timeout') timeout = Number(args.shift());
    else if(a == '-c') calls.push(args.shift());
    else calls.push(fs.readFileSync(a, 'utf-8'));
  }
  if(!calls.length)
    calls.push(
      ...fs
        .readFileSync('/dev/stdin', 'utf-8')
        .split('\n')
        .filter(l => l.trim())
        .map(commandOf),
    );

  wasm ??= import.meta.url.replace(/^file:\/\//, '').replace(/[^/]*$/, '') + '../build/wasm32-unknown-wasi/shish.wasm';
  const sandbox = createSandbox(fs.readFileSync(wasm), fs.realpathSync(dir), timeout * 1000);
  for(const c of calls) console.log(JSON.stringify(sandbox.run(c)));
}

main(scriptArgs.slice(1));
