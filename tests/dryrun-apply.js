/* replays the output of tools/dryrun.js onto a directory, for tests/dryrun-zip.sh
 *
 *   dryrun-apply.js json|calls|async DIR TOP OUTPUT
 *
 * TOP is the path the output uses for DIR, such as "/top". */
import * as fs from 'fs';
import { spawnSync } from 'child_process';

const [mode, dir, top, file] = process.argv.slice(2);
const enc = new TextEncoder(),
  dec = new TextDecoder();

const host = p => {
  if(!p.startsWith(top + '/')) throw new Error('outside of ' + top + ': ' + p);
  return dir + p.slice(top.length);
};

function unbase64(s) {
  const t = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  const r = [];
  let v = 0,
    bits = 0;
  for(const c of s.replace(/=+$/, '')) {
    v = ((v << 6) | t.indexOf(c)) & 0xffffff;
    if((bits += 6) >= 8) r.push((v >> (bits -= 8)) & 255);
  }
  return new Uint8Array(r);
}

const bytes = e => (e.base64 !== undefined ? unbase64(e.base64) : enc.encode(e.content));
const read = p => new Uint8Array(fs.readFileSync(p));
/* qjsm's writeFileSync takes an ArrayBuffer, node's a Uint8Array */
const write = (p, u) => fs.writeFileSync(p, globalThis.scriptArgs ? u.slice().buffer : u);

/* an Edit tool call: old_string must occur exactly once */
function edit(path, { old_string, new_string }) {
  const s = dec.decode(read(path));
  const i = s.indexOf(old_string);
  if(i < 0 || (old_string !== '' && s.indexOf(old_string, i + 1) >= 0)) throw new Error('old_string not unique in ' + path + ': ' + JSON.stringify(old_string));
  write(path, enc.encode(s.slice(0, i) + new_string + s.slice(i + old_string.length)));
}

function remove(path, type) {
  if(type == 'dir') fs.rmdirSync(path);
  else fs.unlinkSync(path);
}

const OPS = {
  write: c => {
    if(c.offset === undefined) return write(host(c.path), bytes(c));
    const old = read(host(c.path)),
      add = bytes(c),
      all = new Uint8Array(Math.max(old.length, c.offset + add.length));
    all.set(old);
    all.set(add, c.offset);
    write(host(c.path), all);
  },
  binary: c => write(host(c.path), unbase64(c.base64)),
  create: c => write(host(c.path), new Uint8Array(0)),
  truncate: c => {
    const r = new Uint8Array(c.size);
    r.set(read(host(c.path)).subarray(0, c.size));
    write(host(c.path), r);
  },
  edit: c => c.edits.forEach(e => edit(host(c.path), e)),
  mkdir: c => fs.mkdirSync(host(c.path)),
  symlink: c => fs.symlinkSync(c.target, host(c.path)),
  rename: c => fs.renameSync(host(c.from), host(c.to)),
  delete: c => remove(host(c.path), c.type),
};

function apply(c) {
  if(!OPS[c.op]) throw new Error('unknown op: ' + c.op);
  OPS[c.op](c);
}

function tool({ name, input }) {
  if(name == 'Write') {
    const p = host(input.file_path);
    fs.mkdirSync(p.replace(/\/[^/]*$/, ''), { recursive: true });
    write(p, enc.encode(input.content));
  } else if(name == 'Edit') edit(host(input.file_path), input);
  else if(name == 'Bash') {
    const r = spawnSync('sh', ['-c', input.command.split(top + '/').join(dir + '/')], { cwd: dir, stdio: 'inherit' });
    if(r.status !== 0) throw new Error('failed: ' + input.command);
  } else throw new Error('unknown tool: ' + name);
}

for(const line of dec.decode(read(file)).split('\n')) {
  if(!line.startsWith('{')) continue;
  const j = JSON.parse(line);
  if(mode == 'json') j.changes.forEach(apply);
  else if(mode == 'calls') tool(j);
  else if(j.event == 'change') apply(j);
}
