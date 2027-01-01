/* a result of createSandbox().run() in the output formats: pure functions, any runtime.
 * result.changes is [{ path, before, after }], each side null or { type, data, target } */
import { editsFor, hunks, lines } from './edits.js';

const enc = new TextEncoder(),
  dec = new TextDecoder();
const CONTEXT = 3;

const equal = (a, b) => a.length == b.length && a.every((x, i) => x === b[i]);
const shq = s => `'${s.replace(/'/g, `'\\''`)}'`;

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

/* bytes as the "content" or, when they are not text, the "base64" member */
export function payload(bytes) {
  const text = textOf(bytes);
  return text === null ? { base64: base64(bytes) } : { content: text };
}

/* the changes as removals (deepest first) followed by creations and modifications */
function split(changes) {
  const removed = [],
    added = [];
  for(const { path, before: a, after: b } of changes) {
    const replaced = a && b && (a.type != b.type || a.target !== b.target);
    if(a && (!b || replaced)) removed.unshift({ path, before: a });
    if(!b) continue;
    if(!a || replaced) added.push({ path, after: b });
    else if(b.type == 'file' && !equal(a.data, b.data)) added.push({ path, before: a, after: b });
  }
  return { removed, added };
}

function created(path, e) {
  if(e.type == 'dir') return { op: 'mkdir', path };
  if(e.type == 'symlink') return { op: 'symlink', path, target: e.target };
  const text = textOf(e.data);
  return text === null ? { op: 'binary', path, base64: base64(e.data) } : { op: 'write', path, content: text };
}

export function modified(path, before, after) {
  const a = textOf(before.data),
    b = textOf(after.data);
  const edits = a !== null && b !== null ? editsFor(a, b) : null;
  return edits ? { op: 'edit', path, edits } : created(path, after);
}

/* the "changes" member of the json format */
export function jsonChanges(changes) {
  const { removed, added } = split(changes);
  return [...removed.map(c => ({ op: 'delete', path: c.path, type: c.before.type })), ...added.map(c => (c.before ? modified(c.path, c.before, c.after) : created(c.path, c.after)))];
}

const call = (name, input) => ({ name, input });
const bash = command => call('Bash', { command });

/* the tool calls with the same effect as `script`; the script itself when that is not known */
export function toolCalls(result, script) {
  if(result.status != 'ok' || result.after_unknown) return [bash(script)];
  const all = jsonChanges(result.changes),
    r = [];
  for(const c of all) {
    const p = c.path;
    if(c.op == 'write') r.push(call('Write', { file_path: p, content: c.content }));
    else if(c.op == 'edit') for(const e of c.edits) r.push(call('Edit', { file_path: p, ...e }));
    else if(c.op == 'delete') r.push(bash(`${c.type == 'dir' ? 'rmdir' : 'rm'} -- ${shq(p)}`));
    else if(c.op == 'symlink') r.push(bash(`ln -s -- ${shq(c.target)} ${shq(p)}`));
    else if(c.op == 'mkdir') {
      /* Write makes the parents of its file */
      if(!all.some(w => w.op == 'write' && w.path.startsWith(p + '/'))) r.push(bash(`mkdir -p -- ${shq(p)}`));
    } else {
      const data = result.changes.find(x => x.path == p).after.data;
      r.push(bash(`printf '${Array.from(data, x => '\\' + x.toString(8).padStart(3, '0')).join('')}' >${shq(p)}`));
    }
  }
  return r;
}

/* "a/x" as git writes it in a header */
const gitPath = p => (/["\\\x00-\x1f]/.test(p) ? `"${p.replace(/["\\\x00-\x1f]/g, c => (c == '"' || c == '\\' ? '\\' + c : '\\' + c.charCodeAt(0).toString(8).padStart(3, '0')))}"` : p);

/* the "@@" sections turning oldText into newText */
function unifiedHunks(oldText, newText) {
  const a = lines(oldText),
    b = lines(newText),
    todo = hunks(a, b),
    line = (mark, l) => mark + (l.endsWith('\n') ? l : l + '\n\\ No newline at end of file\n'),
    range = (from, to) => `${to > from ? from + 1 : from},${to - from}`;
  let r = '';

  while(todo.length) {
    const group = [todo.shift()];
    while(todo.length && todo[0].a0 - group[group.length - 1].a1 <= 2 * CONTEXT) group.push(todo.shift());
    const first = group[0],
      last = group[group.length - 1];
    const lead = Math.min(CONTEXT, first.a0),
      trail = Math.min(CONTEXT, a.length - last.a1);
    r += `@@ -${range(first.a0 - lead, last.a1 + trail)} +${range(first.b0 - lead, last.b1 + trail)} @@\n`;
    let i = first.a0 - lead;
    for(const h of group) {
      while(i < h.a0) r += line(' ', a[i++]);
      while(i < h.a1) r += line('-', a[i++]);
      for(let j = h.b0; j < h.b1; j++) r += line('+', b[j]);
    }
    while(i < last.a1 + trail) r += line(' ', a[i++]);
  }
  return r;
}

const modeOf = e => (e.type == 'symlink' ? '120000' : '100644');
const contentOf = e => (!e ? '' : e.type == 'symlink' ? e.target : textOf(e.data));
const below = (path, root) => (path.startsWith(root + '/') ? path.slice(root.length + 1) : null);

/* the net changes of several calls: each path from its first state to its last */
export function merge(results) {
  const paths = new Map();
  for(const { changes } of results) for(const c of changes) paths.set(c.path, { ...c, before: paths.has(c.path) ? paths.get(c.path).before : c.before });
  return { changes: [...paths.keys()].sort().map(p => paths.get(p)) };
}

/* a git-style patch relative to `root` (git apply, patch -p1). `missing` names what a patch
 * cannot say: binary files, files outside root, empty directories */
export function unifiedDiff(result, root) {
  const { removed, added } = split(result.changes),
    missing = [];
  let text = '';

  for(const { path, before, after } of [...removed, ...added]) {
    const e = after ?? before,
      name = below(path, root);
    if(e.type == 'dir') {
      if(after && !added.some(c => c.path.startsWith(path + '/'))) missing.push('empty directory: ' + path);
      continue;
    }
    const a = contentOf(before),
      b = contentOf(after);
    if(name === null || a === null || b === null) {
      missing.push((name === null ? 'outside the directory: ' : 'binary file: ') + path);
      continue;
    }
    const from = gitPath('a/' + name),
      to = gitPath('b/' + name),
      tab = name.includes(' ') ? '\t' : '';
    text += `diff --git ${from} ${to}\n`;
    if(!before) text += `new file mode ${modeOf(after)}\n`;
    if(!after) text += `deleted file mode ${modeOf(before)}\n`;
    if(a !== b) text += `--- ${before ? from + tab : '/dev/null'}\n+++ ${after ? to + tab : '/dev/null'}\n${unifiedHunks(a, b)}`;
  }
  return { text, missing };
}

/* one line per changed path: A/M/D, name, +added -removed */
export function stat(result, root) {
  const { removed, added } = split(result.changes);
  const row = (op, { path, before, after }) => {
    const e = after ?? before,
      name = below(path, root) ?? path;
    if(e.type == 'dir') return `  ${op} ${name}/`;
    const a = contentOf(before),
      b = contentOf(after);
    if(a === null || b === null) return `  ${op} ${name} (binary)`;
    const h = hunks(lines(a), lines(b));
    const plus = h.reduce((n, x) => n + x.b1 - x.b0, 0),
      minus = h.reduce((n, x) => n + x.a1 - x.a0, 0);
    return `  ${op} ${name}${plus ? ' +' + plus : ''}${minus ? ' -' + minus : ''}`;
  };
  const head = `call ${result.call}: ${result.status}${result.reasons.length ? ': ' + result.reasons.join('; ') : ''}${result.after_unknown ? ' (after an unknown call)' : ''}`;
  return [head, ...removed.map(c => row('D', c)), ...added.map(c => row(c.before ? 'M' : 'A', c))].join('\n') + '\n';
}
