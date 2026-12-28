/* ast/stats.js - what a syntax tree is made of
 *
 * stats(tree, info) counts the tree that "shparse" prints (or toJSON() of a
 * binary AST gives): which nodes, commands, redirections, parameter
 * expansions, assignments, and the strings, which are what the atom table of
 * a binary AST holds. format(s, { top }) turns the result into text.
 * blobInfo(bytes) reads what a binary AST says about itself.
 *
 * Pure functions on JSON values and Uint8Array: no fs, no process, so it runs
 * on qjsm, node, bun, deno and in a browser.
 */

/* the S_* bits of .flag on a string and on a substitution (src/expand.h) */
const S_TABLE = 15, S_SPECIAL = 0xf0, S_VAR = 0xf00;
const S_STRLEN = 0x1000, S_NULL = 0x2000, S_ESCAPED = 0x8000, S_GLOB = 0x10000, S_ARITH = 0x20000, S_BQUOTE = 0x40000, S_HEREDOC = 0x80000;
/* the R_* bits of .flag on a redirect (src/redir.h) */
const R_IN = 1, R_OUT = 2, R_DUP = 8, R_HERE = 16, R_STRIP = 32, R_APPEND = 64, R_CLOBBER = 128;

const QUOTES = ['none', 'double', 'single', 'expr'];
const SPECIAL = ['', '$#', '$*', '$@', '$?', '$-', '$!', '$0-9', '$$'];
const OPERATORS = ['-', '=', '?', '+', '%', '%%', '#', '##', ':', '/', '//', '/#', '/%'];
const DECLARATIONS = new Set(['export', 'readonly', 'local', 'declare', 'typeset']);
const NAME_EQUALS = /^([A-Za-z_][A-Za-z0-9_]*)=/;

/* the kinds that make up an arithmetic expression */
const ARITH = new Set(`number paren_expr conditional_expr logical_or logical_and bitwise_or bitwise_xor bitwise_and equal not_equal
less_than greater_than greater_equal less_equal shift_left shift_right add subtract multiply divide modulo exponent unary_minus
unary_plus logical_not bitwise_not pre_decrement pre_increment post_decrement post_increment assign add_assign sub_assign mul_assign
div_assign mod_assign shl_assign shr_assign and_assign xor_assign or_assign`.split(/\s+/));

/* the buckets of the string lengths, in order */
const LENGTHS = ['0', '1', '2-3', '4-7', '8-15', '16-63', '64+'];

const bump = (m, k, n = 1) => m.set(k, (m.get(k) ?? 0) + n);
const sorted = m => [...m].sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0));
const kids = v => (Array.isArray(v) ? v : v ? [v] : []);
const isNode = v => v && typeof v == 'object' && typeof v.kind == 'string';

/* the text of a word that is one string, else null */
const literal = w => (w?.kind == 'word' && w.list?.length == 1 && w.list[0].kind == 'string' ? w.list[0].stra : null);

/* a LEB128 number at bytes[i]: [value, next i] */
function uleb(bytes, i) {
  let v = 0, shift = 1;

  for(; i < bytes.length; i++) {
    v += (bytes[i] & 0x7f) * shift;
    shift *= 128;

    if(!(bytes[i] & 0x80)) return [v, i + 1];
  }

  return [0, i];
}

/* what the head of a binary AST says: version, size, and for version 2 the number of atoms */
function blobInfo(bytes) {
  const version = bytes[4];
  const info = { bytes: bytes.length, version };

  if(version == 2) {
    const [, at] = uleb(bytes, 5);

    info.atoms = uleb(bytes, at)[0];
  }

  /* a stream: chunks of a length and that many bytes, ended by a length of 0 */
  if(version == 4) {
    let p = 5, len, n = 0;

    for(; ; n++) {
      [len, p] = uleb(bytes, p);

      if(!len || p + len > bytes.length) break;

      p += len;
    }

    info.chunks = n;
  }

  return info;
}

function stats(tree, info = {}) {
  const kinds = new Map(), commands = new Map(), argc = new Map(), pipes = new Map(), redirs = new Map(), fds = new Map();
  const forms = new Map(), quoting = new Map(), varNames = new Map(), assigned = new Map(), declared = new Map(), arith = new Map();
  const values = new Map(), atoms = new Map(), contexts = new Map(), funcs = [], files = new Set();
  const n = { nodes: 0, maxDepth: 0, simple: 0, bgnd: 0, assignOnly: 0, withRedirs: 0, prefixAssigns: 0, hereDocs: 0, subst: 0, backquote: 0, glob: 0, escaped: 0 };
  const cs = { depth: 0, max: 0 }, pe = { depth: 0, max: 0, nested: 0, withOperand: 0, total: 0, arith: 0 };
  let maxLine = 0;

  /* one use of a string; col is the quoting, or "name" for what is no literal */
  const atom = (text, context, col) => {
    const a = atoms.get(text) ?? { uses: 0, contexts: new Map() };

    a.uses++;
    bump(a.contexts, context);
    atoms.set(text, a);

    const row = contexts.get(context) ?? new Map();

    bump(row, col);
    contexts.set(context, row);
  };

  const string = (s, role) => {
    const f = Number(s.flag ?? 0);
    const q = QUOTES[f & S_TABLE];

    bump(quoting, q);
    n.glob += !!(f & S_GLOB);
    n.escaped += !!(f & S_ESCAPED);
    atom(s.stra ?? '', f & S_HEREDOC ? 'here-doc text' : role, q);
  };

  /* the label of a parameter expansion: $x, ${x:-w}, $@, ${#x} ... */
  const form = (p, f) => {
    const sp = (f & S_SPECIAL) >> 4, op = (f & S_VAR) >> 8, colon = f & S_NULL;

    if(f & S_STRLEN) return '${#x}';
    if(sp && !op && !p.word && !colon) return SPECIAL[sp];
    if(op == 8) return '${x:n:m}';
    if(op > 3) return `\${x${OPERATORS[op]}w}`;
    if(!p.word && !colon && !op) return '$x';

    return `\${x${colon ? ':' : ''}${OPERATORS[op]}w}`;
  };

  const redirect = (r, d, role) => {
    const f = Number(r.flag ?? 0), word = literal(kids(r.word)[0]) ?? literal(r.word);
    let label;

    if(f & R_HERE) label = f & R_STRIP ? '<<- here-doc' : '<< here-doc';
    else if(f & R_DUP) label = word == '-' ? `${f & R_OUT ? '>' : '<'}&- close` : f & R_OUT ? '>& dup out' : '<& dup in';
    else if(f & R_APPEND) label = '>> append';
    else if(f & R_CLOBBER) label = '>| clobber';
    else if((f & (R_IN | R_OUT)) == (R_IN | R_OUT)) label = '<> read-write';
    else label = f & R_OUT ? '> out' : '< in';

    n.hereDocs += !!(f & R_HERE);
    bump(redirs, label);
    bump(fds, `${r.fdes ?? (f & R_OUT ? 1 : 0)}`);

    for(const w of kids(r.word)) visit(w, d + 1, f & R_HERE ? 'here-doc text' : 'redirect target');
    for(const w of kids(r.delim)) visit(w, d + 1, 'here-doc delimiter');
  };

  /* a word of an assignment: "name=" then the value parts */
  const assignment = (w, d, table) => {
    const parts = w.list ?? [], m = NAME_EQUALS.exec(parts[0]?.stra ?? '');
    const rest = parts.slice(1);
    const text = (parts[0]?.stra ?? '').slice(m ? m[0].length : 0);
    let kind;

    bump(table, m ? m[1] : '(dynamic)');

    if(!text && !rest.length) kind = 'empty';
    else if(rest.some(p => p.kind == 'command_substitution')) kind = 'command substitution';
    else if(rest.some(p => p.kind != 'string')) kind = rest.some(p => p.kind == 'string') || text ? 'mixed' : 'expansion';
    else kind = 'literal';

    bump(values, kind);
    visit(w, d, 'assignment');
  };

  const simple = (c, d) => {
    const vars = c.vars ?? [], args = c.args ?? [], first = literal(args[0]);

    n.simple++;
    n.bgnd += !!c.bgnd;
    n.withRedirs += !!c.rdir?.length;
    n.prefixAssigns += vars.length;

    if(!args.length) n.assignOnly++;

    bump(commands, args.length ? first ?? '(dynamic)' : '(assignment only)');
    bump(argc, args.length);

    for(const v of vars) assignment(v, d + 1, assigned);

    args.forEach((a, i) => {
      if(i == 0) return visit(a, d + 1, 'command name');
      if(DECLARATIONS.has(first) && NAME_EQUALS.test(a.list?.[0]?.stra ?? '')) return assignment(a, d + 1, declared);

      visit(a, d + 1, 'argument');
    });

    for(const r of c.rdir ?? []) visit(r, d + 1);
  };

  const param = (p, d, role) => {
    const f = Number(p.flag ?? 0), label = form(p, f);

    pe.total++;
    pe.arith += !!(f & S_ARITH);
    bump(forms, label);
    bump(varNames, (f & S_SPECIAL) && !p.word ? SPECIAL[(f & S_SPECIAL) >> 4] : p.name ?? '');
    atom(p.name ?? '', 'parameter name', 'name');

    if(p.word) {
      pe.withOperand++;
      pe.nested += +(pe.depth > 0);
      pe.max = Math.max(pe.max, ++pe.depth);

      for(const w of kids(p.word)) visit(w, d + 1, 'expansion operand');

      pe.depth--;
    }
  };

  function visit(x, d, role = 'command') {
    if(!isNode(x)) return;

    n.nodes++;
    n.maxDepth = Math.max(n.maxDepth, d);
    bump(kinds, x.kind);

    if(ARITH.has(x.kind)) bump(arith, x.kind);

    if(typeof x.loc == 'string') {
      const m = /^(.*):(\d+):\d+$/s.exec(x.loc);

      if(m) {
        files.add(m[1]);
        maxLine = Math.max(maxLine, +m[2]);
        atom(m[1], 'location file', 'name');
      }
    }

    switch (x.kind) {
      case 'simple_command': return simple(x, d);
      case 'string': return string(x, role);
      case 'parameter_expansion': return param(x, d, role);
      case 'redirect': return redirect(x, d, role);
      case 'word': return x.list?.forEach(p => visit(p, d + 1, role));
      case 'command_substitution':
        n.subst++;
        n.backquote += !!(Number(x.flag ?? 0) & S_BQUOTE);
        cs.max = Math.max(cs.max, ++cs.depth);
        x.list?.forEach(c => visit(c, d + 1));
        cs.depth--;
        return;
      case 'pipeline': bump(pipes, `${x.ncmd ?? x.cmds?.length ?? 0}`); break;
      case 'function_definition':
        funcs.push(x.name);
        atom(x.name, 'function name', 'name');
        break;
      case 'for_clause':
        atom(x.varn ?? '', 'for variable', 'name');
        bump(assigned, x.varn ?? '(dynamic)');
        kids(x.args).forEach(a => visit(a, d + 1, 'for list'));
        kids(x.cmds).forEach(c => visit(c, d + 1));
        return kids(x.rdir).forEach(r => visit(r, d + 1));
      case 'case_clause':
        kids(x.word).forEach(w => visit(w, d + 1, 'case subject'));
        return kids(x.list).forEach(c => visit(c, d + 1));
      case 'case_item':
        kids(x.pats).forEach(w => visit(w, d + 1, 'case pattern'));
        return kids(x.cmds).forEach(c => visit(c, d + 1));
    }

    for(const [k, v] of Object.entries(x)) if(k != 'kind') for(const c of kids(v)) visit(c, d + 1, role);
  }

  kids(tree).forEach(c => visit(c, 1));

  /* the atom table: one entry per distinct string */
  const atomList = [...atoms].map(([text, a]) => ({ text, uses: a.uses, bytes: new TextEncoder().encode(text).length, contexts: sorted(a.contexts) }));
  const bytes = atomList.reduce((s, a) => s + a.bytes, 0), inline = atomList.reduce((s, a) => s + a.bytes * a.uses, 0);
  const lengths = new Map();

  for(const a of atomList) bump(lengths, a.bytes == 0 ? '0' : a.bytes == 1 ? '1' : a.bytes < 4 ? '2-3' : a.bytes < 8 ? '4-7' : a.bytes < 16 ? '8-15' : a.bytes < 64 ? '16-63' : '64+');

  const total = atomList.reduce((s, a) => s + a.uses, 0);

  return {
    info,
    nodes: n.nodes,
    kinds: sorted(kinds),
    maxDepth: n.maxDepth,
    roots: kids(tree).length,
    positions: files.size ? { files: [...files], lines: maxLine } : null,
    commands: { simple: n.simple, background: n.bgnd, assignmentOnly: n.assignOnly, withRedirects: n.withRedirs, names: sorted(commands), argc: [...argc].sort((a, b) => a[0] - b[0]), pipelines: [...pipes].sort((a, b) => a[0] - b[0]), functions: funcs },
    redirects: { forms: sorted(redirs), fds: sorted(fds), hereDocs: n.hereDocs },
    atoms: { unique: atomList.length, uses: total, bytes, inline, singletons: atomList.filter(a => a.uses == 1).length, lengths: LENGTHS.filter(k => lengths.has(k)).map(k => [k, lengths.get(k)]), top: atomList.sort((a, b) => b.uses - a.uses || b.bytes - a.bytes || (a.text < b.text ? -1 : 1)), contexts: [...contexts].map(([c, row]) => [c, Object.fromEntries(row)]), quoting: sorted(quoting), glob: n.glob, escaped: n.escaped },
    expansions: { total: pe.total, forms: sorted(forms), names: sorted(varNames), withOperand: pe.withOperand, nested: pe.nested, maxDepth: pe.max, inArithmetic: pe.arith, commandSubstitutions: n.subst, backquoted: n.backquote, substDepth: cs.max, arithmetic: sorted(arith) },
    assignments: { prefix: n.prefixAssigns, names: sorted(assigned), declared: sorted(declared), values: sorted(values) },
  };
}

const bar = (v, max, w = 24) => '█'.repeat(Math.round((w * v) / max));
const pct = (v, t) => (t ? ((100 * v) / t).toFixed(1) : '0.0').padStart(5) + '%';
const show = t => JSON.stringify(t).slice(1, -1).replace(/\\\\/g, '\\');
const cut = (t, w) => (t.length > w ? t.slice(0, w - 1) + '…' : t);

/* rows of [label, count] as a table with percentages and bars */
function histogram(rows, top, total) {
  const shown = rows.slice(0, top), max = Math.max(...shown.map(r => r[1]), 1), w = Math.max(...shown.map(r => `${r[0]}`.length), 1);
  const sum = total ?? rows.reduce((s, r) => s + r[1], 0);
  const lines = shown.map(([k, v]) => `  ${`${k}`.padEnd(w)} ${`${v}`.padStart(6)} ${pct(v, sum)}  ${bar(v, max)}`);

  if(rows.length > top) lines.push(`  ... ${rows.length - top} more`);

  return lines.join('\n') || '  (none)';
}

function format(s, { top = 10 } = {}) {
  const out = [], sect = t => out.push('', `== ${t} ==`);
  const { info, commands: c, atoms: a, expansions: e, assignments: g, redirects: r } = s;

  sect('overview');

  if(info.version) out.push(`  input        binary AST version ${info.version}${info.chunks !== undefined ? ` (a stream of ${info.chunks} chunks)` : ''}, ${info.bytes} bytes${info.atoms !== undefined ? `, ${info.atoms} atoms in its table` : ''}`);
  else out.push('  input        JSON');

  out.push(`  nodes        ${s.nodes} in ${s.kinds.length} kinds, depth ${s.maxDepth}, ${s.roots} commands at the top`);

  if(info.bytes) out.push(`  bytes/node   ${(info.bytes / s.nodes).toFixed(2)}`);

  if(info.atoms !== undefined && info.atoms != a.unique) out.push(`  atoms        ${a.unique} distinct strings in the tree against ${info.atoms} in the table: the JSON has no empty strings around quoted substitutions`);

  out.push(s.positions ? `  positions    ${s.positions.files.length} file${s.positions.files.length == 1 ? '' : 's'}, up to line ${s.positions.lines}` : '  positions    none');

  sect('nodes');
  out.push(histogram(s.kinds, top, s.nodes));

  sect('commands');
  out.push(`  simple commands ${c.simple} (${c.background} in the background, ${c.assignmentOnly} only assignments, ${c.withRedirects} with redirections)`);
  out.push(`  functions       ${c.functions.length}${c.functions.length ? ': ' + cut(c.functions.join(' '), 60) : ''}`);
  out.push('  names:', histogram(c.names, top, c.simple));
  out.push('  words per command (name included):', histogram(c.argc.map(([k, v]) => [`${k} word${k == 1 ? '' : 's'}`, v]), top, c.simple));

  if(c.pipelines.length) out.push('  pipelines by length:', histogram(c.pipelines.map(([k, v]) => [`${k} commands`, v]), top));

  sect('redirections');
  out.push(`  here-documents ${r.hereDocs}`, '  forms:', histogram(r.forms, top), '  file descriptors:', histogram(r.fds, top));

  sect('atoms');
  out.push(`  ${a.unique} distinct strings, ${a.uses} uses (${(a.uses / Math.max(a.unique, 1)).toFixed(2)} per atom), ${a.singletons} used once`);
  out.push(`  ${a.bytes} bytes in a table, ${a.inline} inline: ${a.inline ? ((100 * (a.inline - a.bytes)) / a.inline).toFixed(1) : '0.0'}% of the text saved by sharing`);
  out.push(`  ${a.glob} strings with glob characters, ${a.escaped} with escapes`);
  out.push('  by length (bytes):', histogram(a.lengths, 8, a.unique));
  out.push(`  most used:`);

  const w = Math.min(Math.max(...a.top.slice(0, top).map(x => show(x.text).length), 1), 32);

  for(const x of a.top.slice(0, top)) out.push(`  ${cut(show(x.text), 32).padEnd(w)} ${`${x.uses}`.padStart(6)} x ${`${x.bytes}`.padStart(3)}b  ${x.contexts.slice(0, 3).map(([k, v]) => `${k} ${v}`).join(', ')}`);

  sect('atoms by use and quoting');

  const cols = ['none', 'single', 'double', 'expr', 'name'], cw = Math.max(...a.contexts.map(([k]) => k.length), 7);

  out.push(`  ${''.padEnd(cw)} ${cols.map(k => k.padStart(7)).join('')}   total`);

  for(const [k, row] of a.contexts.sort((x, y) => Object.values(y[1]).reduce((p, q) => p + q, 0) - Object.values(x[1]).reduce((p, q) => p + q, 0)))
    out.push(`  ${k.padEnd(cw)} ${cols.map(q => `${row[q] ?? ''}`.padStart(7)).join('')} ${`${Object.values(row).reduce((p, q) => p + q, 0)}`.padStart(7)}`);

  out.push(`  command substitutions: ${e.commandSubstitutions - e.backquoted} as $( ), ${e.backquoted} as backquotes, nested up to ${e.substDepth} deep`);

  sect('parameter expansions');
  out.push(`  ${e.total} in all: ${e.withOperand} with an operand, ${e.nested} inside the operand of another, operands nest up to ${e.maxDepth} deep, ${e.inArithmetic} in arithmetic`);
  out.push('  forms:', histogram(e.forms, top, e.total), '  most used names:', histogram(e.names, top, e.total));

  sect('assignments');
  out.push(`  ${g.prefix} in front of commands or alone, ${g.declared.reduce((p, q) => p + q[1], 0)} on export/readonly/local lines`);
  out.push('  values:', histogram(g.values, top), '  assigned names:', histogram(g.names, top), '  declared names:', histogram(g.declared, top));

  sect('arithmetic operators');
  out.push(histogram(e.arithmetic, top));

  return out.slice(1).join('\n') + '\n';
}

export { stats, format, blobInfo };
