/* text changes as old_string/new_string replacements: pure functions, any runtime */

export const lines = s => s.match(/[^\n]*\n|[^\n]+$/g) ?? [];

/* the differing line ranges [{ a0, a1, b0, b1 }] of a and b */
export function hunks(a, b) {
  let head = 0,
    tail = 0;
  while(head < a.length && head < b.length && a[head] === b[head]) head++;
  while(tail < a.length - head && tail < b.length - head && a[a.length - 1 - tail] === b[b.length - 1 - tail]) tail++;
  const n = a.length - head - tail,
    m = b.length - head - tail;
  if(!n && !m) return [];
  /* too large for the table: one hunk over the whole middle */
  if(!n || !m || n * m > 4e6) return [{ a0: head, a1: head + n, b0: head, b1: head + m }];

  /* len[i][j]: the longest common subsequence of a[i..] and b[j..] */
  const len = Array.from({ length: n + 1 }, () => new Int32Array(m + 1));
  for(let i = n - 1; i >= 0; i--) for(let j = m - 1; j >= 0; j--) len[i][j] = a[head + i] === b[head + j] ? len[i + 1][j + 1] + 1 : Math.max(len[i + 1][j], len[i][j + 1]);

  const r = [];
  let open = null;
  for(let i = 0, j = 0; i < n || j < m; ) {
    if(i < n && j < m && a[head + i] === b[head + j]) {
      open = null;
      i++;
      j++;
      continue;
    }
    if(!open) r.push((open = { a0: head + i, a1: head + i, b0: head + j, b1: head + j }));
    if(j >= m || (i < n && len[i + 1][j] >= len[i][j + 1])) open.a1 = head + ++i;
    else open.b1 = head + ++j;
  }
  return r;
}

/* [{ old_string, new_string }] that turn oldText into newText when applied in order, each
 * old_string occurring exactly once at that point; null when there is no such list */
export function editsFor(oldText, newText) {
  if(!oldText) return null;
  const a = lines(oldText),
    b = lines(newText),
    todo = hunks(a, b),
    edits = [];
  let work = a.slice(),
    shift = 0;

  while(todo.length) {
    const h = todo.shift();
    const start = h.a0 + shift,
      limit = todo.length ? todo[0].a0 + shift : work.length;
    let from = start,
      to = h.a1 + shift,
      found = false;
    const text = work.join('');

    for(;;) {
      const s = work.slice(from, to).join('');
      if(s && text.indexOf(s) === text.lastIndexOf(s)) {
        found = true;
        break;
      }
      if(from == 0 && to == limit) break;
      if(from > 0) from--;
      if(to < limit) to++;
    }

    if(!found) {
      if(!todo.length) return null;
      const next = todo.shift();
      todo.unshift({ a0: h.a0, a1: next.a1, b0: h.b0, b1: next.b1 });
      continue;
    }

    const repl = [...work.slice(from, start), ...b.slice(h.b0, h.b1), ...work.slice(h.a1 + shift, to)];
    edits.push({ old_string: work.slice(from, to).join(''), new_string: repl.join('') });
    work.splice(from, to - from, ...repl);
    shift += h.b1 - h.b0 - (h.a1 - h.a0);
  }
  return edits;
}
