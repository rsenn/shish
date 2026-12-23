#!/usr/bin/env bun
import { readFileSync } from 'node:fs';
import readline from 'node:readline/promises';
import { stdin as input, stdout as output } from 'node:process';

const WASM_PATH = process.env.SHUTIL_WASM || './shutil.wasm';

// --- Emscripten / Wasm Full Wiring ---
const wasmBuffer = readFileSync(WASM_PATH);
const utf8Decoder = new TextDecoder('utf-8');
const utf8Encoder = new TextEncoder();

const ENOSYS = -38;
class ExitStatus { constructor(code) { this.code = code; } }
class LongJmp {}

const SHUTIL_IMPORTS = {
  i: '___syscall_fcntl64', h: '___syscall_fstat64', t: '___syscall_newfstatat', p: '___syscall_openat',
  n: '___syscall_unlinkat', k: '__emscripten_throw_longjmp', q: '__msync_js', r: '__munmap_js',
  l: '_emscripten_resize_heap', c: '_exit', j: '_fd_close', s: '_fd_fdstat_get', o: '_fd_read', m: '_fd_write',
  a: 'invoke_ii', b: 'invoke_iii', e: 'invoke_iiii', g: 'invoke_v', d: 'invoke_vi', f: 'invoke_vii'
};
const SHUTIL_EXPORTS = { memory: 'u', table: 'w', ctors: 'v', free: 'x', format: 'z', malloc: 'A', parse: 'B', setThrew: 'D', restore: 'E', current: 'G' };

let ex;
const heap = () => new DataView(ex[SHUTIL_EXPORTS.memory].buffer);
const u8 = () => new Uint8Array(ex[SHUTIL_EXPORTS.memory].buffer);

const host = {
  _fd_write(fd, iov, iovcnt, pnum) {
    let n = 0;
    for(let i = 0; i < iovcnt; i++) {
      const base = heap().getUint32(iov + i * 8, true);
      const len = heap().getUint32(iov + i * 8 + 4, true);
      const str = utf8Decoder.decode(u8().subarray(base, base + len));
      (fd === 2 ? console.error : console.log)(str);
      n += len;
    }
    heap().setUint32(pnum, n, true);
    return 0;
  },
  _fd_read() { return 0; },
  _fd_close() { return 0; },
  ___syscall_openat() { return -2; },
  ___syscall_getcwd(buf) {
    u8().set([0x2f, 0], buf);
    return 2;
  },
  ___syscall_umask: () => 18,
  ___syscall_getuid32: () => 1000,
  ___syscall_geteuid32: () => 1000,
  ___syscall_getgid32: () => 1000,
  ___syscall_getegid32: () => 1000,
  ___syscall_fcntl64: (fd, cmd) => (cmd === 3 ? 2 : 0),
  ___syscall_unlinkat: () => 0,
  ___syscall_fstat64(fd, buf) { return 0; },
  ___syscall_newfstatat() { return -2; },
  _exit: code => { throw new ExitStatus(code); },
  __emscripten_throw_longjmp: () => { throw new LongJmp(); },
  _emscripten_resize_heap: size => {
    const oldBuffer = ex[SHUTIL_EXPORTS.memory].buffer;
    if (size > oldBuffer.byteLength) {
      // Memory growth is handled automatically by WebAssembly.Memory if allowed, 
      // but we can catch requests here.
    }
    return 1;
  },
  __msync_js: () => 0,
  __munmap_js: () => 0,
  _fd_fdstat_get: () => 0
};

const invoke = (index, ...args) => {
  const sp = ex[SHUTIL_EXPORTS.current]();
  try {
    return ex[SHUTIL_EXPORTS.table].get(index)(...args);
  } catch(e) {
    ex[SHUTIL_EXPORTS.restore](sp);
    if(!(e instanceof LongJmp)) throw e;
    ex[SHUTIL_EXPORTS.setThrew](1, 0);
  }
};

const imports = {};
for(const [letter, name] of Object.entries(SHUTIL_IMPORTS)) {
  imports[letter] = name.startsWith('invoke_') ? (...args) => invoke(...args)
    : name in host ? (...args) => host[name](...args)
    : name.startsWith('___syscall_') ? () => ENOSYS
    : () => 0;
}

const mod = new WebAssembly.Module(wasmBuffer);
const inst = new WebAssembly.Instance(mod, { a: imports });
ex = inst.exports;
if (typeof ex[SHUTIL_EXPORTS.ctors] === 'function') ex[SHUTIL_EXPORTS.ctors]();

// --- Helpers ---
function putString(s) {
  const encoded = utf8Encoder.encode(s);
  const ptr = ex[SHUTIL_EXPORTS.malloc](encoded.length + 1);
  u8().set(encoded, ptr);
  u8()[ptr + encoded.length] = 0;
  return ptr;
}

function readString(ptr) {
  if (!ptr) return null;
  let len = 0;
  const memBytes = u8();
  while (memBytes[ptr + len] !== 0) len++;
  return utf8Decoder.decode(memBytes.subarray(ptr, ptr + len));
}

const shutil = {
  format(source) {
    const ptr = putString(source);
    const outPtr = ex[SHUTIL_EXPORTS.format](ptr);
    ex[SHUTIL_EXPORTS.free](ptr);
    if (!outPtr) return { ok: false };
    const text = readString(outPtr);
    ex[SHUTIL_EXPORTS.free](outPtr);
    return { ok: true, text };
  },
  parse(source, locMode = 'both') {
    const LOC_MODE = { none: 0, loc: 1, range: 2, both: 3 };
    const ptr = putString(source);
    const outPtr = ex[SHUTIL_EXPORTS.parse](ptr, LOC_MODE[locMode] ?? 3);
    ex[SHUTIL_EXPORTS.free](ptr);
    if (!outPtr) return { ok: false };
    const text = readString(outPtr);
    ex[SHUTIL_EXPORTS.free](outPtr);
    try {
      return { ok: true, ast: JSON.parse(text) };
    } catch {
      return { ok: false };
    }
  }
};

// --- AST & Refactoring Helpers ---

function locToOffset(source, loc) {
  const m = /:(\d+):(\d+)$/.exec(loc);
  if (!m) return -1;
  const line = +m[1], col = +m[2];
  let offset = 0, ln = 1;
  for (let i = 0; i < source.length && ln < line; i++) {
    if (source[i] === '\n') ln++;
    offset = i + 1;
  }
  return offset + (col - 1);
}

function walk(node, visit, parent, key) {
  if (Array.isArray(node)) {
    for (let i = 0; i < node.length; i++) walk(node[i], visit, node, i);
    return;
  }
  if (!node || typeof node !== 'object') return;
  if (node.kind) visit(node, parent, key);
  for (const k in node) {
    if (k === 'kind' || k === 'loc') continue;
    walk(node[k], visit, node, k);
  }
}

function startOf(node, source) {
  if (Array.isArray(node.range)) return node.range[0];
  if (node.loc) return locToOffset(source, node.loc);
  return -1;
}

function findVarOccurrences(ast, source, name) {
  const edits = [];
  walk(ast, function (node) {
    if (node.kind === 'word' && Array.isArray(node.list)) {
      const first = node.list[0];
      if (first && first.kind === 'string' && typeof first.stra === 'string' &&
          first.stra.slice(0, name.length + 1) === name + '=') {
        const start = startOf(first, source);
        if (start >= 0) edits.push({ offset: start, length: name.length });
      }
    }
    if (node.kind === 'parameter_expansion' && node.name === name) {
      const pstart = startOf(node, source);
      if (pstart >= 0) edits.push({ offset: pstart, length: name.length });
    }
  });
  return edits;
}

function spliceEdits(source, edits, text) {
  const sorted = edits.slice().sort((a, b) => b.offset - a.offset);
  let out = source;
  for (let i = 0; i < sorted.length; i++) {
    const e = sorted[i];
    const repl = e.text !== undefined ? e.text : text;
    out = out.slice(0, e.offset) + repl + out.slice(e.offset + e.length);
  }
  return out;
}

function renameVar(source, ast, oldName, newName) {
  return spliceEdits(source, findVarOccurrences(ast, source, oldName), newName);
}

// --- REPL Loop ---

async function runRepl() {
  const rl = readline.createInterface({ input, output });
  console.log('Shutil Bun REPL & CLI');
  console.log('Commands: format "<script>", parse "<script>", rename <old> <new> <script>');
  console.log('Type "exit" to quit.\n');

  try {
    while (true) {
      const line = await rl.question('shutil> ');
      const trimmed = line.trim();
      if (!trimmed || trimmed === 'exit') break;

      if (trimmed.startsWith('format ')) {
        const code = trimmed.slice(7).replace(/^["']|["']$/g, '');
        const res = shutil.format(code);
        console.log(res.ok ? res.text : 'Error formatting script');
      } else if (trimmed.startsWith('parse ')) {
        const code = trimmed.slice(6).replace(/^["']|["']$/g, '');
        const res = shutil.parse(code, 'both');
        console.log(res.ok ? JSON.stringify(res.ast, null, 2) : 'Error parsing script');
      } else if (trimmed.startsWith('rename ')) {
        const parts = trimmed.slice(7).split(' ');
        if (parts.length < 3) {
          console.log('Usage: rename <old> <new> <script>');
          continue;
        }
        const oldName = parts[0];
        const newName = parts[1];
        const code = parts.slice(2).join(' ').replace(/^["']|["']$/g, '');
        const parsed = shutil.parse(code, 'range');
        if (!parsed.ok) {
          console.log('Error parsing for rename');
          continue;
        }
        console.log(renameVar(code, parsed.ast, oldName, newName));
      } else {
        console.log('Unknown command.');
      }
    }
  } finally {
    rl.close();
  }
}

const args = process.argv.slice(2);
if (args.length > 0) {
  const cmd = args[0];
  const inputCode = args.slice(1).join(' ');
  if (cmd === 'format') {
    const res = shutil.format(inputCode);
    if (res.ok) console.log(res.text);
    else console.error('Format failed');
  } else {
    console.log(`Unknown CLI command: ${cmd}`);
  }
} else {
  await runRepl();
}