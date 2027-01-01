/* the wasi_snapshot_preview1 imports of shish.wasm over a vfs.js provider.
 * every mutation is announced first: hooks.touch(path) */
import { asBytes } from './overlay.js';

const E = { EACCES: 2, EBADF: 8, EEXIST: 20, EINVAL: 28, EIO: 29, EISDIR: 31, ELOOP: 32, ENOENT: 44, ENOSYS: 52, ENOTDIR: 54, ENOTEMPTY: 55, EPERM: 63, ESPIPE: 70, EROFS: 69 };
const enc = new TextEncoder(),
  dec = new TextDecoder();

export class Exit {
  constructor(code) {
    this.code = code;
  }
}

const fail = code => Object.assign(new Error(code), { code });

export function normalize(p) {
  const out = [];
  for(const s of p.split('/')) {
    if(s == '..') out.pop();
    else if(s != '' && s != '.') out.push(s);
  }
  return '/' + out.join('/');
}

const parentOf = p => p.slice(0, p.lastIndexOf('/')) || '/';

function inode(p) {
  let h = 2166136261;
  for(let i = 0; i < p.length; i++) h = Math.imul(h ^ p.charCodeAt(i), 16777619);
  return BigInt(h >>> 0);
}

const typeOf = st => (st.isDirectory() ? 3 : st.isSymbolicLink() ? 7 : 4);

/* hooks: touch(path) before a change, probe(path, open) stdout(bytes) stderr(bytes), optional
 * syscall(), did(op, data) after a change, and sink(path, bytes), which takes a file write
 * over when it returns true */
export function createWasi(fs, { args, env, hooks }) {
  let memory;
  const u8 = () => new Uint8Array(memory.buffer),
    dv = () => new DataView(memory.buffer);
  const str = (ptr, len) => dec.decode(u8().slice(ptr, ptr + len));
  const fds = new Map([
    [0, { tty: 0 }],
    [1, { tty: 1 }],
    [2, { tty: 2 }],
    [3, { path: '/', dir: true }],
  ]);
  const get = fd => {
    const f = fds.get(fd);
    if(!f) throw fail('EBADF');
    return f;
  };

  /* follows the symlinks of the parents, and of the last name when `follow` */
  function resolve(dirfd, ptr, len, follow, open = false) {
    const raw = str(ptr, len);
    let p = normalize(raw.startsWith('/') ? raw : get(dirfd).path + '/' + raw);
    hooks.probe(p, open);
    for(let hops = 0; p != '/'; hops++) {
      if(hops > 40) throw fail('ELOOP');
      const dir = fs.realpathSync(parentOf(p));
      p = (dir == '/' ? '' : dir) + p.slice(p.lastIndexOf('/'));
      let st;
      try {
        st = fs.lstatSync(p);
      } catch(e) {
        break;
      }
      if(!follow || !st.isSymbolicLink()) break;
      const t = fs.readlinkSync(p);
      p = normalize(t.startsWith('/') ? t : dir + '/' + t);
    }
    return p;
  }

  const lstat = p => {
    try {
      return fs.lstatSync(p);
    } catch(e) {
      return null;
    }
  };

  /* announces `p` and everything below it */
  function touchTree(p) {
    hooks.touch(p);
    if(lstat(p)?.isDirectory()) for(const n of fs.readdirSync(p)) touchTree(p + '/' + n);
  }

  const read = f => (f.path == '/dev/null' ? new Uint8Array(0) : fs.readFileSync(f.path));

  function write(f, bytes, offset) {
    if(f.path == '/dev/null' || hooks.sink?.(f.path, bytes)) return;
    hooks.touch(f.path);
    const old = fs.readFileSync(f.path);
    const r = new Uint8Array(Math.max(old.length, offset + bytes.length));
    r.set(old);
    r.set(bytes, offset);
    fs.writeFileSync(f.path, asBytes(r));
    hooks.did?.('write', { path: f.path, offset, bytes });
  }

  const iovs = (ptr, n) => {
    const d = dv(),
      r = [];
    for(let i = 0; i < n; i++) r.push([d.getUint32(ptr + 8 * i, true), d.getUint32(ptr + 8 * i + 4, true)]);
    return r;
  };

  function scatter(data, ptr, n) {
    let done = 0;
    for(const [buf, len] of iovs(ptr, n)) {
      const part = data.subarray(done, done + len);
      u8().set(part, buf);
      done += part.length;
    }
    return done;
  }

  function gather(ptr, n) {
    const parts = iovs(ptr, n).map(([buf, len]) => u8().slice(buf, buf + len));
    const r = new Uint8Array(parts.reduce((s, p) => s + p.length, 0));
    let o = 0;
    for(const p of parts) (r.set(p, o), (o += p.length));
    return r;
  }

  function filestat(ptr, path, type, size, mtimeMs) {
    u8().fill(0, ptr, ptr + 64);
    const d = dv(),
      t = BigInt(Math.round(mtimeMs || 0)) * 1000000n;
    d.setBigUint64(ptr, 1n, true);
    d.setBigUint64(ptr + 8, inode(path), true);
    d.setUint8(ptr + 16, type);
    d.setBigUint64(ptr + 24, 1n, true);
    d.setBigUint64(ptr + 32, BigInt(size), true);
    for(const o of [40, 48, 56]) d.setBigUint64(ptr + o, t, true);
  }

  function strings(list, ptrs, buf) {
    for(const s of list) {
      const b = enc.encode(s + '\0');
      dv().setUint32(ptrs, buf, true);
      u8().set(b, buf);
      ptrs += 4;
      buf += b.length;
    }
  }

  function sizes(list, count, size) {
    dv().setUint32(count, list.length, true);
    dv().setUint32(size, enc.encode(list.join('\0') + (list.length ? '\0' : '')).length, true);
  }

  const envList = Object.entries(env).map(([k, v]) => k + '=' + v);

  const calls = {
    args_get: (p, b) => strings(args, p, b),
    args_sizes_get: (c, s) => sizes(args, c, s),
    environ_get: (p, b) => strings(envList, p, b),
    environ_sizes_get: (c, s) => sizes(envList, c, s),
    clock_time_get: (id, precision, out) => dv().setBigUint64(out, BigInt(Date.now()) * 1000000n, true),
    proc_exit(code) {
      throw new Exit(code);
    },
    poll_oneoff(inp, out, n, count) {
      const d = dv();
      for(let i = 0; i < n; i++) {
        u8().fill(0, out + 32 * i, out + 32 * i + 32);
        d.setBigUint64(out + 32 * i, d.getBigUint64(inp + 48 * i, true), true);
        d.setUint8(out + 32 * i + 10, d.getUint8(inp + 48 * i + 8));
      }
      d.setUint32(count, n, true);
    },
    fd_close(fd) {
      get(fd);
      fds.delete(fd);
    },
    fd_renumber(a, b) {
      fds.set(b, get(a));
      fds.delete(a);
    },
    fd_fdstat_get(fd, out) {
      const f = get(fd);
      u8().fill(0, out, out + 24);
      const d = dv();
      d.setUint8(out, f.tty !== undefined ? 2 : f.dir ? 3 : 4);
      d.setUint16(out + 2, f.append ? 1 : 0, true);
      d.setBigUint64(out + 8, 0x3fffffffn, true);
      d.setBigUint64(out + 16, 0x3fffffffn, true);
    },
    fd_fdstat_set_flags(fd, flags) {
      get(fd).append = !!(flags & 1);
    },
    fd_filestat_get(fd, out) {
      const f = get(fd);
      if(f.tty !== undefined) return filestat(out, 'tty', 2, 0, 0);
      const st = fs.statSync(f.path);
      filestat(out, f.path, f.path == '/dev/null' ? 2 : typeOf(st), st.size, st.mtimeMs);
    },
    fd_filestat_set_size(fd, size) {
      const f = get(fd);
      if(f.path == '/dev/null') return;
      hooks.touch(f.path);
      const r = new Uint8Array(Number(size));
      r.set(fs.readFileSync(f.path).subarray(0, r.length));
      fs.writeFileSync(f.path, asBytes(r));
      hooks.did?.('truncate', { path: f.path, size: r.length });
    },
    fd_prestat_get(fd, out) {
      if(fd != 3) throw fail('EBADF');
      dv().setUint32(out, 0, true);
      dv().setUint32(out + 4, 1, true);
    },
    fd_prestat_dir_name(fd, ptr) {
      u8()[ptr] = 47;
    },
    fd_read(fd, v, n, out) {
      const f = get(fd);
      let done = 0;
      if(f.tty === undefined) {
        done = scatter(read(f).subarray(f.pos), v, n);
        f.pos += done;
      }
      dv().setUint32(out, done, true);
    },
    fd_pread(fd, v, n, offset, out) {
      dv().setUint32(out, scatter(read(get(fd)).subarray(Number(offset)), v, n), true);
    },
    fd_write(fd, v, n, out) {
      const f = get(fd),
        bytes = gather(v, n);
      if(f.tty === 1) hooks.stdout(bytes);
      else if(f.tty === 2) hooks.stderr(bytes);
      else if(f.tty === undefined) {
        if(f.append) f.pos = read(f).length;
        write(f, bytes, f.pos);
        f.pos += bytes.length;
      }
      dv().setUint32(out, bytes.length, true);
    },
    fd_seek(fd, offset, whence, out) {
      const f = get(fd);
      if(f.tty !== undefined) throw fail('ESPIPE');
      const pos = [0, f.pos, whence == 2 ? read(f).length : 0][whence] + Number(offset);
      if(pos < 0) throw fail('EINVAL');
      f.pos = pos;
      dv().setBigUint64(out, BigInt(pos), true);
    },
    fd_tell(fd, out) {
      dv().setBigUint64(out, BigInt(get(fd).pos ?? 0), true);
    },
    /* the same bytes on every run: a dry run is repeatable */
    random_get(ptr, len) {
      for(let i = 0; i < len; i++) u8()[ptr + i] = (i * 167 + 13) & 255;
    },
    fd_readdir(fd, buf, len, cookie, used) {
      const f = get(fd),
        names = ['.', '..', ...fs.readdirSync(f.path).sort()];
      let o = 0;
      for(let i = Number(cookie); i < names.length && o < len; i++) {
        const name = enc.encode(names[i]),
          p = normalize(f.path + '/' + names[i]),
          rec = new Uint8Array(24 + name.length),
          d = new DataView(rec.buffer);
        d.setBigUint64(0, BigInt(i + 1), true);
        d.setBigUint64(8, inode(p), true);
        d.setUint32(16, name.length, true);
        d.setUint8(20, i < 2 ? 3 : typeOf(fs.lstatSync(p)));
        rec.set(name, 24);
        const part = rec.subarray(0, len - o);
        u8().set(part, buf + o);
        o += part.length;
      }
      dv().setUint32(used, o, true);
    },
    path_open(dirfd, dirflags, ptr, len, oflags, rights, inherit, fdflags, out) {
      const p = resolve(dirfd, ptr, len, dirflags & 1, true);
      let st = lstat(p);
      if(st && oflags & 4) throw fail('EEXIST');
      if(!st) {
        if(!(oflags & 1)) throw fail('ENOENT');
        hooks.touch(p);
        fs.writeFileSync(p, asBytes(new Uint8Array(0)));
        st = fs.lstatSync(p);
        hooks.did?.('create', { path: p });
      }
      if(st.isSymbolicLink()) throw fail('ELOOP');
      if(oflags & 2 && !st.isDirectory()) throw fail('ENOTDIR');
      if(oflags & 8 && p != '/dev/null') {
        if(st.isDirectory()) throw fail('EISDIR');
        hooks.touch(p);
        fs.writeFileSync(p, asBytes(new Uint8Array(0)));
        if(st.size) hooks.did?.('truncate', { path: p, size: 0 });
      }
      let fd = 4;
      while(fds.has(fd)) fd++;
      fds.set(fd, { path: p, dir: st.isDirectory(), pos: 0, append: !!(fdflags & 1) });
      dv().setUint32(out, fd, true);
    },
    path_filestat_get(dirfd, flags, ptr, len, out) {
      const p = resolve(dirfd, ptr, len, flags & 1),
        st = fs.lstatSync(p);
      filestat(out, p, p == '/dev/null' ? 2 : typeOf(st), st.size, st.mtimeMs);
    },
    path_filestat_set_times(dirfd, flags, ptr, len) {
      const p = resolve(dirfd, ptr, len, flags & 1);
      fs.lstatSync(p);
    },
    path_create_directory(dirfd, ptr, len) {
      const p = resolve(dirfd, ptr, len, false);
      if(lstat(p)) throw fail('EEXIST');
      hooks.touch(p);
      fs.mkdirSync(p, false);
      hooks.did?.('mkdir', { path: p });
    },
    path_remove_directory(dirfd, ptr, len) {
      const p = resolve(dirfd, ptr, len, false);
      hooks.touch(p);
      fs.rmdirSync(p);
      hooks.did?.('delete', { path: p, type: 'dir' });
    },
    path_unlink_file(dirfd, ptr, len) {
      const p = resolve(dirfd, ptr, len, false);
      hooks.touch(p);
      const type = lstat(p)?.isSymbolicLink() ? 'symlink' : 'file';
      fs.unlinkSync(p);
      hooks.did?.('delete', { path: p, type });
    },
    path_rename(ofd, optr, olen, nfd, nptr, nlen) {
      const a = resolve(ofd, optr, olen, false),
        b = resolve(nfd, nptr, nlen, false);
      fs.lstatSync(a);
      if(a == b) return;
      touchTree(a);
      if(lstat(a).isDirectory()) {
        const below = p => fs.readdirSync(p).forEach(n => (hooks.touch(b + p.slice(a.length) + '/' + n), lstat(p + '/' + n).isDirectory() && below(p + '/' + n)));
        below(a);
      }
      touchTree(b);
      /* what the rename replaces: undefined nothing, null not a regular file */
      const st = lstat(b),
        old = st && (st.isFile() ? new Uint8Array(fs.readFileSync(b)) : null);
      fs.renameSync(a, b);
      hooks.did?.('rename', { from: a, to: b, old });
    },
    path_readlink(dirfd, ptr, len, buf, size, used) {
      const t = enc.encode(fs.readlinkSync(resolve(dirfd, ptr, len, false))).subarray(0, size);
      u8().set(t, buf);
      dv().setUint32(used, t.length, true);
    },
    path_symlink(tptr, tlen, dirfd, ptr, len) {
      const p = resolve(dirfd, ptr, len, false);
      if(lstat(p)) throw fail('EEXIST');
      hooks.touch(p);
      fs.symlinkSync(str(tptr, tlen), p);
      hooks.did?.('symlink', { path: p, target: str(tptr, tlen) });
    },
    path_link() {
      throw fail('ENOSYS');
    },
  };

  const imports = {};
  for(const [name, f] of Object.entries(calls))
    imports[name] = (...a) => {
      hooks.syscall?.();
      try {
        f(...a);
        return 0;
      } catch(e) {
        if(e instanceof Exit) throw e;
        if(!(e.code in E)) hooks.stderr(enc.encode(`dryrun: ${name}: ${e.message}\n`));
        return E[e.code] ?? E.EIO;
      }
    };

  return {
    imports,
    start(instance) {
      memory = instance.exports.memory;
      try {
        instance.exports._start();
      } catch(e) {
        if(e instanceof Exit) return e.code;
        throw e;
      }
      return 0;
    },
  };
}
