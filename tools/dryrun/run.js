/* one script in shish.wasm over an overlay that outlives it: what it changed, and whether
 * that is all it would have changed */
import { payload } from './formats.js';
import { asBytes, createOverlay } from './overlay.js';
import { createWasi, Exit } from './wasi.js';

const TRACE = '/.dryrun-trace';
const dec = new TextDecoder();

const quote = s => `'${s.replace(/'/g, `'\\''`)}'`;

/* why a line of the evaluator trace means that something did not run */
function traceReason(line) {
  const m = /^\[\d+:\d+\] ([\w.]+)\((.*)/.exec(line);
  if(!m) return;
  const [, event, args] = m;
  if(event == 'job.new') return 'background job';
  if(event == 'exec.program.fork_failed' || event == 'exec.program.execve_failed') return 'external program: ' + /path=("(?:[^"\\]|\\.)*")/.exec(args)?.[1];
  if(event == 'exec.lookup' && args.includes('kind=H_PROGRAM, path=NULL')) return 'command not available: ' + /name=("(?:[^"\\]|\\.)*")/.exec(args)?.[1];
}

const STRING = /"(?:[^"\\]|\\.)*"/g;

/* the words of an exec.command trace line; the trace's \xNN is JSON's \u00NN */
function traceArgv(line) {
  const m = /^\[\d+:\d+\] exec\.command\(.*?, argv=\[((?:"(?:[^"\\]|\\.)*"(?:, )?)*)\]/.exec(line);
  return m && (m[1].match(STRING) ?? []).map(s => JSON.parse(s.replace(/\\(x(..)|.)/g, (all, c, hex) => (hex ? '\\u00' + hex : all))));
}

function entry(fs, path) {
  let st;
  try {
    st = fs.lstatSync(path);
  } catch(e) {
    return null;
  }
  if(st.isDirectory()) return { type: 'dir' };
  if(st.isSymbolicLink()) return { type: 'symlink', target: fs.readlinkSync(path) };
  return { type: 'file', data: fs.readFileSync(path) };
}

/* a sandbox over the host directory `root`: run(script, emit) -> result, changes carry over.
 * result.changes has the touched paths, for formats.js.
 * emit, if given, gets the events of the call while it runs: start command stdout stderr
 * change (one per file system operation) unknown end
 * a call is stopped at its first system call after `timeout` milliseconds */
export function createSandbox(wasmBytes, root, timeout = 10000) {
  const module = new WebAssembly.Module(wasmBytes),
    fs = createOverlay(root);
  const inside = p => [root, '/tmp', '/dev/null', '/.nopath', TRACE].some(d => p == d || p.startsWith(d + '/'));
  /* the parents of root may be looked at, but listing one would miss its other entries */
  const above = p => p == '/' || root.startsWith(p + '/');
  let calls = 0,
    tainted = false;

  function run(script, emit) {
    const before = new Map(),
      reasons = new Set(),
      out = [],
      err = [];
    const deadline = Date.now() + timeout;
    let expired = false,
      traced = false,
      partial = '',
      /* the first command is the cd put before the script */
      commands = 0;
    const call = ++calls;
    const event = (name, data) => emit?.({ event: name, call, ...data });
    const unknown = why => {
      if(!reasons.has(why)) event('unknown', { reason: why });
      reasons.add(why);
    };

    const hooks = {
      touch: p => {
        if(p != TRACE && p != '/dev/null' && !before.has(p)) before.set(p, entry(fs, p));
      },
      probe: (p, open) => {
        if(!inside(p) && (open || !above(p))) unknown('path outside the directory: ' + p);
      },
      syscall: () => {
        if(Date.now() > deadline) {
          expired = true;
          throw new Exit(-1);
        }
      },
      did: (op, { bytes, ...data }) => {
        if(![data.path, data.from].includes(TRACE)) event('change', { op, ...data, ...(bytes && payload(bytes)) });
      },
      sink: (p, bytes) => {
        if(p != TRACE) return false;
        const all = (partial + dec.decode(bytes)).split('\n');
        partial = all.pop();
        for(const line of all) {
          traced = true;
          const why = traceReason(line);
          if(why) unknown(why);
          if(!emit) continue;
          const argv = traceArgv(line);
          if(argv && commands++) event('command', { argv });
        }
        return true;
      },
      stdout: b => (out.push(dec.decode(b)), event('stdout', { data: out.at(-1) })),
      stderr: b => (err.push(dec.decode(b)), event('stderr', { data: err.at(-1) })),
    };

    event('start', { command: script });
    fs.writeFileSync(TRACE, asBytes(new Uint8Array(0)));
    const wasi = createWasi(fs, {
      /* the WASI build starts in "/" */
      args: ['shish', '-c', `cd ${quote(root)} || exit; ${script}`],
      env: { HOME: root, PATH: '/.nopath', SHISH_TRACE: 'exec,job,sh', SHISH_TRACE_FILE: TRACE },
      hooks,
    });
    let exit = -1;
    try {
      exit = wasi.start(new WebAssembly.Instance(module, { wasi_snapshot_preview1: wasi.imports }));
    } catch(e) {
      unknown('shell crashed: ' + e.message);
    }
    if(expired) unknown('time limit');
    if(!traced) unknown('no trace: shish.wasm needs -DENABLE_TRACE=ON');

    const result = { call, status: reasons.size ? 'unknown' : 'ok', reasons: [...reasons], exit, stdout: out.join(''), stderr: err.join(''), changes: [...before.keys()].sort().map(path => ({ path, before: before.get(path), after: entry(fs, path) })) };
    /* an earlier unknown call may have left the tree different from a real run */
    if(tainted) result.after_unknown = true;
    tainted ||= reasons.size > 0;
    event('end', { status: result.status, reasons: result.reasons, exit, ...(result.after_unknown && { after_unknown: true }) });
    return result;
  }

  return { run };
}
