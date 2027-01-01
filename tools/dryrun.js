#!/usr/bin/env qjsm
/* dryrun.js: what would these shell tool calls change? runs them in shish.wasm over a
 * copy-on-write view of one directory; the directory itself is never written.
 * qjsm, or node 26.12+ with --experimental-vfs; see HELP. */
import * as fs from 'fs';
import { jsonChanges, merge, stat, toolCalls, unifiedDiff } from './dryrun/formats.js';
import { zipProvider } from './dryrun/overlay.js';
import { createSandbox } from './dryrun/run.js';

const HELP = `usage: dryrun.js [-C DIR] [--wasm FILE] [--timeout SECONDS] [--async | --sync] [-f FORMAT] [-c SCRIPT]... [FILE]...
  -C DIR       the directory the calls work in (default: .), or a zip as a file or http(s) URL;
               its one top folder is the directory, as in GitHub's source zips
  --wasm FILE  shish.wasm (default: $SHISH_WASM, else build/wasm32-unknown-wasi/shish.wasm)
  --timeout N  seconds a call may run (default: 10)
  --sync       the accumulated changes, after each call (default)
  --async      every change as it is made, as events
  -f, --format with --sync: json (default), calls, diff or stat
  -c SCRIPT    one call; FILE is one call too, in the order given
  without -c and FILE, stdin has one call per line: {"command":...} or {"input":{"command":...}}

json: one line per call {call, status, reasons, exit, stdout, stderr, changes}
  status "unknown": something did not run, the changes may be incomplete
  changes: write(content) edit(edits) binary(base64) mkdir symlink(target) delete(type)
calls: one line per tool call {name, input} (Write, Edit, Bash) with the same effect on the
  files; an unknown call, and each one after it, stays a Bash call with its script
diff: one patch for all calls, relative to DIR, for git apply; what it cannot say is a "#"
  line, exit status 1
stat: status and changed paths, to read
--async: one line per event {event, call, ...}
  start(command) command(argv) stdout(data) stderr(data) unknown(reason)
  change(op, ...): create(path) write(path, offset, content or base64) truncate(path, size)
    mkdir(path) symlink(path, target) rename(from, to) delete(path, type)
    edit(path, edits): a file made by the call was renamed over path (sed -i, > tmp; mv)
  end(status, reasons, exit)
`;

function commandOf(line) {
  const j = JSON.parse(line);
  const c = typeof j == 'string' ? j : (j.command ?? j.input?.command);
  if(typeof c != 'string') throw new Error('no command in: ' + line);
  return c;
}

const emit = e => {
  process.stdout.write(JSON.stringify(e) + '\n');
};

/* the formats with text per call: (result, script, root) -> the text to print */
const FORMATS = {
  json: r => JSON.stringify({ ...r, changes: jsonChanges(r.changes) }) + '\n',
  calls: (r, script) =>
    toolCalls(r, script)
      .map(t => JSON.stringify(t) + '\n')
      .join(''),
  stat: (r, script, root) => stat(r, root),
};

/* one patch for the run, since git apply cannot take a file twice; false if incomplete */
function printDiff(results, root) {
  const { text, missing } = unifiedDiff(merge(results), root);
  const notes = [...results.flatMap(r => r.reasons.map(why => `call ${r.call}: ${why}`)), ...missing];
  process.stdout.write(notes.map(n => `# ${n}\n`).join('') + text);
  return !notes.length;
}

/* the tree of a zip file or URL: its provider and its one top folder */
async function openZip(from) {
  let file = from,
    temp;
  if(/^https?:/.test(from)) {
    const r = await fetch(from);
    if(!r.ok) throw new Error(`${from}: HTTP ${r.status}`);
    file = temp = `${process.env.TMPDIR || '/tmp'}/dryrun-${Date.now()}-${Math.floor(Math.random() * 1e9)}.zip`;
    fs.writeFileSync(temp, new Uint8Array(await r.arrayBuffer()));
  }
  const lower = await zipProvider(file),
    top = lower.readdirSync('/');
  if(top.length != 1 || !lower.statSync('/' + top[0]).isDirectory()) throw new Error(from + ': not a single top folder');
  /* qjsm reads the file again for every member: the caller removes it at the end */
  return { root: '/' + top[0], lower, temp };
}

async function main(args) {
  let dir = '.',
    wasm = process.env.SHISH_WASM,
    timeout = 10,
    format,
    async = false;
  const calls = [];
  while(args.length) {
    const a = args.shift();
    if(a == '-h' || a == '--help') return console.log(HELP.trimEnd());
    if(a == '-C') dir = args.shift();
    else if(a == '--wasm') wasm = args.shift();
    else if(a == '--timeout') timeout = Number(args.shift());
    else if(a == '--async') async = true;
    else if(a == '--sync') async = false;
    else if(a == '-f' || a == '--format') format = args.shift();
    else if(a == '-c') calls.push(args.shift());
    else calls.push(fs.readFileSync(a, 'utf-8'));
  }
  if(async && format) throw new Error('-f goes with --sync');
  format ??= 'json';
  if(format != 'diff' && !FORMATS[format]) throw new Error('unknown format: ' + format);
  if(!calls.length)
    calls.push(
      ...fs
        .readFileSync('/dev/stdin', 'utf-8')
        .split('\n')
        .filter(l => l.trim())
        .map(commandOf),
    );

  wasm ??= import.meta.url.replace(/^file:\/\//, '').replace(/[^/]*$/, '') + '../build/wasm32-unknown-wasi/shish.wasm';
  const { root, lower, temp } = /^https?:|\.zip$/i.test(dir) ? await openZip(dir) : { root: fs.realpathSync(dir) };
  try {
    report(createSandbox(fs.readFileSync(wasm), root, timeout * 1000, lower), root, calls, format, async);
  } finally {
    if(temp) fs.unlinkSync(temp);
  }
}

function report(sandbox, root, calls, format, async) {
  if(format == 'diff') {
    if(!printDiff(calls.map(c => sandbox.run(c)), root)) process.exitCode = 1;
    return;
  }
  if(async) return calls.forEach(c => sandbox.run(c, emit));
  for(const c of calls) {
    process.stdout.write(FORMATS[format](sandbox.run(c), c, root));
  }
}

await main(process.argv.slice(2));
if(process.exitCode) process.exit(process.exitCode);
