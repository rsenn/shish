#!/usr/bin/env bun run 
import { readFileSync } from 'node:fs';

const WASM_PATH = process.env.SHUTIL_WASM || './shutil.wasm';
const wasmBuffer = readFileSync(WASM_PATH);
const utf8Decoder = new TextDecoder('utf-8');
const utf8Encoder = new TextEncoder();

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
  _fd_read(fd, iov, iovcnt, pnum) {
    heap().setUint32(pnum, 0, true);
    return 0;
  },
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
  ___syscall_fstat64() { return 0; },
  ___syscall_newfstatat() { return -2; },
  _exit: code => { throw new Error(`Exit code: ${code}`); },
  __emscripten_throw_longjmp: () => { throw new LongJmp(); },
  _emscripten_resize_heap: () => 1,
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
    : name.startsWith('___syscall_') ? () => -38
    : () => 0;
}

const mod = new WebAssembly.Module(wasmBuffer);
const inst = new WebAssembly.Instance(mod, { a: imports });
ex = inst.exports;
if (typeof ex[SHUTIL_EXPORTS.ctors] === 'function') ex[SHUTIL_EXPORTS.ctors]();

function putString(s) {
  const encoded = utf8Encoder.encode(s);
  const ptr = ex[SHUTIL_EXPORTS.malloc](encoded.length + 1);
  u8().set(encoded, ptr);
  u8()[ptr + encoded.length] = 0;
  return ptr;
}

function readString(ptr) {
  if (!ptr) return null;
  const buffer = ex[SHUTIL_EXPORTS.memory].buffer;
  const memBytes = new Uint8Array(buffer);
  
  // Find null terminator starting from ptr
  let end = ptr;
  while (end < memBytes.length && memBytes[end] !== 0) {
    end++;
  }
  
  // Decode directly using TextDecoder on the exact slice
  return utf8Decoder.decode(memBytes.subarray(ptr, end));
}

function parseScript(source) {
  const ptr = putString(source);
  const outPtr = ex[SHUTIL_EXPORTS.parse](ptr, 1); // 1 = range mode
  ex[SHUTIL_EXPORTS.free](ptr);
  if (!outPtr) return null;
  
  const text = readString(outPtr);
  ex[SHUTIL_EXPORTS.free](outPtr);
  
  if (!text) return null;
  
  try {
    return JSON.parse(text);
  } catch (err) {
    console.error('JSON Parse Error:', err.message);
    // Helpful debug output if it fails again
    console.error('Snippet received length:', text.length);
    return null;
  }
}

// --- Pretty Printer ---

function prettyPrintAst(node, prefix = '', isLast = true) {
  if (Array.isArray(node)) {
    node.forEach((item, index) => {
      prettyPrintAst(item, prefix, index === node.length - 1);
    });
    return;
  }
  if (!node || typeof node !== 'object') return;

  const connector = isLast ? '└── ' : '├── ';
  const childPrefix = prefix + (isLast ? '    ' : '│   ');

  let desc = node.kind ? `\x1b[36m${node.kind}\x1b[0m` : 'node';
  
  const extra = [];
  if (node.name) extra.push(`name="${node.name}"`);
  if (node.stra) extra.push(`stra="${node.stra}"`);
  if (extra.length) desc += ` \x1b[90m(${extra.join(', ')})\x1b[0m`;

  console.log(prefix + connector + desc);

  const keys = Object.keys(node).filter(k => k !== 'kind' && k !== 'loc' && k !== 'range');
  keys.forEach((key, index) => {
    const val = node[key];
    const subIsLast = index === keys.length - 1;
    const keyLabel = `\x1b[33m${key}\x1b[0m`;

    if (val !== null && typeof val === 'object') {
      console.log(childPrefix + (subIsLast ? '└── ' : '├── ') + keyLabel + ':');
      prettyPrintAst(val, childPrefix + (subIsLast ? '    ' : '│   '), true);
    } else {
      console.log(childPrefix + (subIsLast ? '└── ' : '├── ') + `${keyLabel}: ${val}`);
    }
  });
}

// --- Input Handling (File or STDIN) ---

async function getScriptContent() {
  const arg = process.argv[2];
  if (!arg || arg === '-') {
    // Read from stdin
    const chunks = [];
    for await (const chunk of process.stdin) {
      chunks.push(chunk);
    }
    return Buffer.concat(chunks).toString('utf-8');
  } else {
    // Read from file path
    return readFileSync(arg, 'utf-8');
  }
}

const script = await getScriptContent();

if (!script.trim()) {
  console.error('Error: No script content provided.');
  console.error('Usage: bun shutil-tree.js [file.sh | -]');
  process.exit(1);
}

console.log(`\x1b[1mAnalyzing Input AST:\x1b[0m\n`);
const ast = parseScript(script);

if (ast) {
  prettyPrintAst(ast);
} else {
  console.error('Failed to parse script or generate AST.');
  process.exit(1);
}