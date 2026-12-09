/**
 * wasi-host-idb.js - keeps one VFS snapshot in IndexedDB.
 *
 * ```js
 * const store = idbStore('shish-vfs');
 * const snap = await store.load();            // null when nothing was saved
 * await store.save(vfs.snapshot());           // replaces the saved snapshot
 * await store.clear();
 * ```
 *
 * Run it on the main thread: the Worker is blocked inside the wasm, so it
 * posts each snapshot (onPersist of createHost) and the page saves it here.
 * Saves are serialised and a newer snapshot replaces one still waiting.
 */

const STORE = 'vfs';
const KEY = 'snapshot';

function open(name) {
  return new Promise((resolve, reject) => {
    const req = indexedDB.open(name, 1);
    req.onupgradeneeded = () => req.result.createObjectStore(STORE);
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}

function run(db, mode, fn) {
  return new Promise((resolve, reject) => {
    const tx = db.transaction(STORE, mode);
    const req = fn(tx.objectStore(STORE));
    tx.oncomplete = () => resolve(req && req.result);
    tx.onerror = tx.onabort = () => reject(tx.error);
  });
}

export function idbStore(name = 'shish-vfs') {
  const db = open(name);
  let running = null,
    waiting;

  async function flush() {
    while(waiting) {
      const snap = waiting;
      waiting = undefined;
      await run(await db, 'readwrite', s => s.put(snap, KEY));
    }
    running = null;
  }

  return {
    async load() {
      const v = await run(await db, 'readonly', s => s.get(KEY));
      return v === undefined ? null : v;
    },

    save(snap) {
      waiting = snap;
      if(!running) running = flush();
      return running;
    },

    async clear() {
      waiting = undefined;
      await run(await db, 'readwrite', s => s.delete(KEY));
    },
  };
}
