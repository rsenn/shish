/* one script in shish.wasm over an overlay that outlives it: what it changed, and whether
 * that is all it would have changed */
import { editsFor } from './edits.js';
import { createOverlay } from './overlay.js';
import { createWasi, Exit } from './wasi.js';

const TRACE = '/.dryrun-trace';
const enc = new TextEncoder(),
  dec = new TextDecoder();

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

const equal = (a, b) => a.length == b.length && a.every((x, i) => x === b[i]);

function textOf(bytes) {
  const s = dec.decode(bytes);
  return !s.includes('\0') && equal(enc.encode(s), bytes) ? s : null;
}

function base64(bytes) {
  const t = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  let r = '';
  for(let i = 0; i < bytes.length; i += 3) {
    const v = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
    r += t[v >> 18] + t[(v >> 12) & 63] + (i + 1 < bytes.length ? t[(v >> 6) & 63] : '=') + (i + 2 < bytes.length ? t[v & 63] : '=');
  }
  return r;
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

function created(path, e) {
  if(e.type == 'dir') return { op: 'mkdir', path };
  if(e.type == 'symlink') return { op: 'symlink', path, target: e.target };
  const text = textOf(e.data);
  return text === null ? { op: 'binary', path, base64: base64(e.data) } : { op: 'write', path, content: text };
}

function modified(path, before, after) {
  const a = textOf(before.data),
    b = textOf(after.data);
  const edits = a !== null && b !== null ? editsFor(a, b) : null;
  return edits ? { op: 'edit', path, edits } : created(path, after);
}

/* the changes since the pre-images, removals (deepest first) before creations */
function changes(fs, before) {
  const removed = [],
    added = [];
  for(const path of [...before.keys()].sort()) {
    const a = before.get(path),
      b = entry(fs, path);
    if(a && (!b || a.type != b.type || a.target !== b.target)) removed.unshift({ op: 'delete', path, type: a.type });
    if(!b) continue;
    if(!a || a.type != b.type || a.target !== b.target) added.push(created(path, b));
    else if(b.type == 'file' && !equal(a.data, b.data)) added.push(modified(path, a, b));
  }
  return [...removed, ...added];
}

/* a sandbox over the host directory `root`: run(script) -> result, changes carry over.
 * a call is stopped at its first system call after `timeout` milliseconds */
export function createSandbox(wasmBytes, root, timeout = 10000) {
  const module = new WebAssembly.Module(wasmBytes),
    fs = createOverlay(root);
  const inside = p => [root, '/tmp', '/dev/null', '/.nopath', TRACE].some(d => p == d || p.startsWith(d + '/'));
  /* the parents of root may be looked at, but listing one would miss its other entries */
  const above = p => p == '/' || root.startsWith(p + '/');
  let calls = 0,
    tainted = false;

  function run(script) {
    const before = new Map(),
      reasons = new Set(),
      out = [],
      err = [];
    const deadline = Date.now() + timeout;
    let expired = false,
      traced = false,
      partial = '';

    const hooks = {
      touch: p => {
        if(p != TRACE && p != '/dev/null' && !before.has(p)) before.set(p, entry(fs, p));
      },
      probe: (p, open) => {
        if(!inside(p) && (open || !above(p))) reasons.add('path outside the directory: ' + p);
      },
      syscall: () => {
        if(Date.now() > deadline) {
          expired = true;
          throw new Exit(-1);
        }
      },
      sink: (p, bytes) => {
        if(p != TRACE) return false;
        const all = (partial + dec.decode(bytes)).split('\n');
        partial = all.pop();
        for(const line of all) {
          traced = true;
          const why = traceReason(line);
          if(why) reasons.add(why);
        }
        return true;
      },
      stdout: b => out.push(dec.decode(b)),
      stderr: b => err.push(dec.decode(b)),
    };

    fs.writeFileSync(TRACE, new Uint8Array(0));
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
      reasons.add('shell crashed: ' + e.message);
    }
    if(expired) reasons.add('time limit');
    if(!traced) reasons.add('no trace: shish.wasm needs -DENABLE_TRACE=ON');

    const result = { call: ++calls, status: reasons.size ? 'unknown' : 'ok', reasons: [...reasons], exit, stdout: out.join(''), stderr: err.join(''), changes: changes(fs, before) };
    /* an earlier unknown call may have left the tree different from a real run */
    if(tainted) result.after_unknown = true;
    tainted ||= reasons.size > 0;
    return result;
  }

  return { run };
}
