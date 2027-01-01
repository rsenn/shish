/* the layers of a dry run: a writable MemoryProvider over one host directory or zip */

/* qjsm has qjs-modules' vfs, node its own: 26.12+ with --experimental-vfs */
const { default: vfs } = await import(globalThis.scriptArgs ? 'vfs' : 'node:vfs').catch(e => {
  throw new Error('dryrun.js needs qjsm, or node 26.12+ run with --experimental-vfs: ' + e.message);
});
const { ComposableProvider, MemoryProvider, RealFSProvider, VirtualProvider } = vfs;

const fail = code => Object.assign(new Error(code), { code });

/* the host directory `root` at its own absolute path, read-only; of its parents only the names
 * that lead to it exist */
class RootProvider extends VirtualProvider {
  #root;
  #real = new RealFSProvider('/');

  constructor(root) {
    super();
    this.#root = root;
  }
  get readonly() {
    return true;
  }
  get supportsSymlinks() {
    return true;
  }
  #inside(p) {
    return p == this.#root || p.startsWith(this.#root + '/');
  }
  #above(p) {
    return p == '/' || this.#root.startsWith(p + '/');
  }
  #check(p) {
    if(!this.#inside(p) && !this.#above(p)) throw fail('ENOENT');
    return p;
  }
  statSync(p) {
    return this.#real.statSync(this.#check(p));
  }
  lstatSync(p) {
    return this.#real.lstatSync(this.#check(p));
  }
  readlinkSync(p) {
    return this.#real.readlinkSync(this.#check(p));
  }
  readFileSync(p) {
    return this.#real.readFileSync(this.#check(p));
  }
  /* node:vfs reads a file through this */
  openSync(p, flags = 'r', mode) {
    if(flags != 'r' && flags != 0) throw fail('EROFS');
    return this.#real.openSync(this.#check(p), flags, mode);
  }
  readdirSync(p, options) {
    if(!this.#above(p)) return this.#real.readdirSync(this.#check(p), options);
    const next = this.#root.slice(p == '/' ? 1 : p.length + 1).split('/')[0];
    return this.#real.readdirSync(p, options).filter(e => (e.name ?? e) == next);
  }
}

/* node:vfs takes only a Buffer */
export const asBytes = u => (globalThis.scriptArgs ? u : Buffer.from(u.buffer, u.byteOffset, u.byteLength));

/* a read-only provider over the zip `file`: its tree starts at "/" */
export async function zipProvider(file) {
  if(globalThis.scriptArgs) return new vfs.ArchiveProvider(file);
  const [{ ZipBuffer }, fs] = await Promise.all([import('node:zlib'), import('node:fs')]);
  return new vfs.ZipProvider(new ZipBuffer(fs.readFileSync(file)));
}

export function createOverlay(root, lower = new RootProvider(root)) {
  const top = new MemoryProvider();
  top.mkdirSync('/tmp', false);
  top.mkdirSync('/dev', false);
  top.writeFileSync('/dev/null', asBytes(new Uint8Array(0)));
  return new ComposableProvider([top, lower]);
}
