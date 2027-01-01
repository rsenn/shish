/* the layers of a dry run: a writable MemoryProvider over one host directory */
import { ComposableProvider, MemoryProvider, RealFSProvider, VirtualProvider } from 'vfs';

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
  readdirSync(p) {
    if(!this.#above(p)) return this.#real.readdirSync(this.#check(p));
    return [this.#root.slice(p == '/' ? 1 : p.length + 1).split('/')[0]];
  }
}

export function createOverlay(root) {
  const top = new MemoryProvider();
  top.mkdirSync('/tmp', false);
  top.mkdirSync('/dev', false);
  top.writeFileSync('/dev/null', new Uint8Array(0));
  return new ComposableProvider([top, new RootProvider(root)]);
}
