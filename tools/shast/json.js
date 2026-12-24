/* shast/json.js - the text of a syntax tree: JSON, JSON5 and NDJSON
 *
 * parseText(text, parsers) reads what "shparse" prints in any of these forms,
 * stringify(tree, indent) writes JSON. No file or process I/O.
 */

/* what "shparse -5" writes, rewritten as strict JSON: bare keys, single
 * quotes, hex numbers, trailing commas and comments */
const RELAXED = /'(?:\\[^]|[^'\\])*'|"(?:\\[^]|[^"\\])*"|([A-Za-z_$][\w$]*)(?=\s*:)|0x[\da-fA-F]+|\/\/[^\n]*|\/\*[^]*?\*\/|,(?=\s*[}\]])/g;
const strict = s =>
  s.replace(RELAXED, (m, key) => {
    if(key) return `"${key}"`;
    if(m[0] == '"') return m;
    if(m[0] == '0') return `${Number(m)}`;
    if(m[0] != "'") return '';

    return `"${m.slice(1, -1).replace(/\\(x[\da-fA-F]{2}|\r?\n|[^])|"/g, (e, c) => {
      if(c === undefined) return '\\"';
      if(c[0] == 'x') return `\\u00${c.slice(1)}`;
      if(c == 'v') return '\\u000b';
      if(c == '0') return '\\u0000';
      if(c == "'") return c;

      return /^\r?\n$/.test(c) ? '' : e;
    })}"`;
  });

/* the tree from JSON, JSON5 or either one value a line (NDJSON). json5 and
 * jsonl are the parsers of Bun or qjsm, when there are any */
function parseText(text, { json5, jsonl } = {}) {
  let error;

  try {
    return JSON.parse(text);
  } catch(e) {
    error = e;
  }

  const one = json5 ? s => json5.parse(s) : s => JSON.parse(strict(s));

  try {
    return one(text);
  } catch(e) {}

  /* parseChunk(), as parse() drops what follows a bad line without a word */
  const r = jsonl?.parseChunk(text);

  if(r && !r.error && r.done) return r.values;

  try {
    return text.split('\n').filter(l => l.trim()).map(one);
  } catch(e) {
    throw error;
  }
}

/* indent 0: one line */
const stringify = (tree, indent) =>
  indent === 0 ? JSON.stringify(tree, null, 1).replace(/\n */g, ' ') : JSON.stringify(tree, null, indent ?? undefined);

export { parseText, stringify };
