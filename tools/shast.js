/* shast.js - convert a shish AST between its JSON and binary forms
 *
 *   shast.js [-b | -j | -d | -k | -s | -t | --stats] [--heredoc] [--procsubst] [--append] [--dollar-quotes] [-f] [-P] [-I] [-T] [-m | -w N] [-o FILE] [FILE | -]
 *
 *   -b      JSON -> binary AST
 *   -j      binary AST -> JSON        (default for binary input)
 *   -d      dump: offset, bytes and meaning of every frame of the binary AST,
 *           like objdump -d (JSON input is converted first)
 *   -k      like -d, every value as key=value
 *   -s      shell source               (default for JSON input)
 *   --heredoc  -s with here-documents in place of here-strings
 *   --procsubst  -s with named pipes in place of <(list) and >(list)
 *   --append  -s with name=${name}word in place of name+=word
 *   --dollar-quotes  -s with "$(printf ...)" for strings with control characters
 *   -t      trace of "shish -n" on a binary AST or a shell script
 *   --stats what the tree is made of: nodes, commands, atoms, expansions, ...
 *   -P      leave the positions out of the binary AST
 *   -I      strings inline in the binary AST, no atom table
 *   -T      write a stream: one blob per command, run as it arrives (implies -b)
 *   -m      minified JSON output      -w N   indent width (default 2), 0: one line
 *   -o FILE write to FILE instead of stdout
 *
 * A binary AST is told by its magic and JSON by a "[" or "{" after whitespace.
 * Anything else is a shell script, which "shparse" ($SHPARSE, else on PATH)
 * turns into JSON first. Without a mode option a binary AST becomes JSON, the
 * others are printed as shell source. A binary AST made with -b is
 * byte-identical to the one "shparse -S" makes from the same script, and
 * "shish FILE" runs it without parsing. Runs on qjsm, node, bun and deno
 * (deno needs --import-map for the bare names); a browser uses
 * ast/binary.js, ast/json.js, ast/printer.js, transform/*.js and shast-lib.js directly.
 */

import { spawnSync } from 'child_process';
import { closeSync, existsSync, fstatSync, mkdtempSync, openSync, readFileSync, readSync, rmdirSync, statSync, unlinkSync, writeFileSync, writeSync } from 'fs';
import process from 'process';
import { isBinary, toBinary, toJSON, toStream, extensionPosition } from './ast/binary.js';
import { parseText, stringify } from './ast/json.js';
import { dump } from './shast-lib.js';
import { blobInfo, format as formatStats, stats } from './ast/stats.js';
import { print, layout } from './ast/printer.js';
import { herestringToHeredoc } from './transform/herestring.js';
import { procsubstToFifo } from './transform/procsubst.js';
import { appendToAssign } from './transform/append.js';
import { dollarQuoteToPrintf } from './transform/dollarquote.js';

const enc = new TextEncoder(), dec = new TextDecoder();

/* Bun has these built in, qjsm as modules; elsewhere parseText() does without */
const load = async (name, key) => {
  if(globalThis.Bun?.[key]) return globalThis.Bun[key];

  try {
    return (await import(name))[key];
  } catch(e) {
    return undefined;
  }
};
const parsers = { json5: await load('json5', 'JSON5'), jsonl: await load('jsonl', 'JSONL') };
const read = data => parseText(dec.decode(data), parsers);

const HELP = `usage: shast.js [OPTIONS] [FILE | -]
       shast.js -h | --help

Convert a shish syntax tree between its two forms, or dump the binary one:

  JSON        what "shparse" prints. Easy to read, to compare and to
              transform with tools such as jq.
  binary AST  what "shparse -S" writes. "shish FILE" runs it without parsing
              it again, "shformat FILE" prints it as script text.

FILE is the input; "-" or no FILE reads standard input. The input kind is
told by its first bytes, so with no mode option a binary AST becomes JSON and
anything else is taken as JSON and printed as shell source. The JSON may be JSON5 or one value
a line, what "shparse -5" and "shparse -n" write.

Modes (the last one given wins):
  -b          JSON -> binary AST. The result is byte-identical to what
              "shparse -S" writes for the same script. -b rejects
              here-strings, process substitution and "+=".
  -j          Binary AST -> JSON, the same document "shparse -D" prints.
              A shell script gives the JSON of "shparse".
  -d          Dump a binary AST, like "objdump -d". Each line shows an offset,
              the bytes of one frame in octal and what they mean. Node names
              form a tree, a list is shown as its count, like (3), and "@N"
              refers to the list at offset N. A word or a part of one is shown as
              shell text, such as "\${x:-y}".
              JSON input is converted to binary first.
  -s          Print the tree as shell source, from binary AST or JSON. This is
              the default for JSON input and for a shell script.
  --heredoc   Like -s, with every here-string written as a here-document, so
              a POSIX shell can run the result.
  --procsubst
              Like -s, with <(list) and >(list) rewritten with named pipes. May
              be given together with --heredoc.
  --dollar-quotes
              Like -s, with control characters in quoted strings written as
              "\$(printf ...)", for shells without \$'...'.
  --append    Like -s, with name+=word rewritten as name=\${name}word. May be
              given together with the two above.
  --layout    With -s: keep each word on its line and column, using the
              positions in the tree, comments too (shparse -C). What the tree does
              not hold, such as quote style, is the printer's.
  -t          Trace: start "shish -n" on FILE, a binary AST or a shell script,
              with an empty environment (no PATH) and SHISH_TRACE=all, and
              print the trace. Nothing of the script runs. The shish is $SHISH,
              else the one on PATH, built with ENABLE_TRACE.
  -k          Like -d, but every value is shown as key=value and every list
              with its member, like .args[3].
  --stats     Summarise the tree: a sorted histogram of its nodes, then
              commands (names, arguments, pipelines), redirections, the
              strings (the atoms of the binary form: how often each is used,
              where, and how it is quoted), parameter expansions, assignments
              and arithmetic. Works on a binary AST or on JSON.
  --top N     With --stats: the length of each list (default 10).
  --stats=json
              The same numbers as JSON.

Dump options:
  -f, --show-flags
              Show the flags of each record, such as "name,loc".
  --node-names[=column]
              Name the nodes as "enum kind" does: N_SIMPLECMD, not
              simple_command.
              With "=column" the names stay and the N_* or A_* name is added
              as a column before them.
  --number-branches
              Number the items of a list with two or more, "\u2500\u0031\u2500", "\u2500\u0032\u2500".
  --color     Colour every field, its bytes and its text alike. This is the
              default on a terminal and into a pager, but not with -o.
  --no-color  No colour. Setting NO_COLOR does the same.

Binary output:
  -P          Leave out the script positions, as "shparse -S -P" does.
  -I          Write strings inside their records instead of an atom table,
              as "shparse -I" does. Reading needs no option.
  -T          Write a stream, as "shparse -T" does: one blob per command, each
              behind its length, so that "shish" can run a command as soon as
              its blob has arrived. Implies -b. Comments between commands are not written.

JSON output:
  -m          Minified, on one line.
  -w N        Indent by N spaces (default 2). With 0 everything is on one
              line, still with a space between the tokens.

Other:
  -o FILE     Write to FILE instead of standard output.
  -h, --help  Show this text.

A FILE that is neither a binary AST nor starts with "[" or "{" is a shell
script and goes through "shparse" ($SHPARSE, else the one on PATH) first. Write
a script that starts with "[ test ]" or "{ list; }" behind a comment line.

Examples:
  shast.js --heredoc script.sh                   # rewrite a script
  shparse script.sh | shast.js -b -o script.ast  # script -> binary AST
  shish script.ast                               # run it

  shparse script.sh | jq '...' | shast.js -b -o changed.ast
                                                 # change the tree on the way

  shast.js -d script.ast | less -R               # look at the bytes

The JSON must have the shape "shparse" writes: node objects with "kind", the
fields of that kind, and "loc" or "range" when positions are wanted. Numbers
above 2^53 and strings that are not valid UTF-8 do not survive the JSON.

Exit status: 0 success, 1 bad input, 2 bad option. See "man shast".
`;

function readAll(file) {
  if(file != '-') return new Uint8Array(readFileSync(file));

  const parts = [], buf = new Uint8Array(65536);

  for(let n = 1; n > 0; ) {
    try {
      if((n = readSync(0, buf)) > 0) parts.push(buf.slice(0, n));
    } catch(e) {
      /* a non-blocking pipe has nothing yet (node, bun), or is at its end */
      if(e.code == 'EOF') break;
      if(e.code != 'EAGAIN') throw e;
    }
  }

  const all = new Uint8Array(parts.reduce((s, c) => s + c.length, 0));

  parts.reduce((o, c) => (all.set(c, o), o + c.length), 0);
  return all;
}

function writeAll(file, data) {
  if(file) return writeFileSync(file, data);

  for(let o = 0; o < data.length; )
    try {
      o += writeSync(1, data, o, data.length - o);
    } catch(e) {
      if(e.code == 'EPIPE') process.exit(0);
      if(e.code != 'EAGAIN') throw e;
    }
}

class UsageError extends Error {}

/* the program in the variable of the same name, else on PATH */
function findProgram(name) {
  const variable = name.toUpperCase(), { PATH = '' } = process.env;
  const found = process.env[variable] || PATH.split(':').map(dir => `${dir || '.'}/${name}`).find(existsSync);

  if(!found) throw new Error(`no ${name} on PATH, set ${variable}`);

  return found;
}

/* "[" or "{" after whitespace */
function isJSON(data) {
  const c = data.find(b => b != 0x20 && !(b >= 0x09 && b <= 0x0d));

  return c == 0x5b || c == 0x7b;
}

/* a shell script as the JSON that shparse writes, errors go to stderr. A file
 * is named to shparse, anything else is redirected to its stdin: qjsm's
 * spawnSync() neither takes "input" nor returns "stdout" */
function parseScript(data, comments, input) {
  const shparse = findProgram('shparse');
  const dir = mkdtempSync(`${process.env.TMPDIR || '/tmp'}/shast.`);
  const script = `${dir}/script`, json = `${dir}/json`;

  try {
    /* "-r both": -b needs the byte offsets too */
    const args = ['-r', 'both', ...(comments ? ['-C'] : []), '-o', json];
    let r;

    if(input != '-' && statSync(input).isFile()) {
      r = spawnSync(shparse, [...args, input], { stdio: 'inherit' });
    } else {
      writeFileSync(script, data);
      r = spawnSync('sh', ['-c', 'f=$1; shift; exec "$0" "$@" <"$f"', shparse, script, ...args], { stdio: 'inherit' });
    }

    if(r.error) throw r.error;
    if(r.status !== 0) throw new Error('shparse failed');

    return new Uint8Array(readFileSync(json));
  } finally {
    for(const file of [script, json]) if(existsSync(file)) unlinkSync(file);

    rmdirSync(dir);
  }
}

/* runs "shish -n" with nothing but the trace variables: it writes the trace
 * itself, to stdout or to outFile */
function trace(input, outFile) {
  /* shish appends to its trace file */
  if(outFile) writeFileSync(outFile, '');

  const r = spawnSync(findProgram('shish'), ['-n', ...(input == '-' ? [] : [input.includes('/') ? input : `./${input}`])], {
    env: { SHISH_TRACE: 'all', SHISH_TRACE_FILE: outFile || '/dev/stdout' },
    stdio: 'inherit',
  });

  if(r.error) throw r.error;

  process.exit(r.status ?? 1);
}

/* colour in the dump: a terminal on stdout, or a pipe (a pager) while the
 * process has a controlling terminal, which opening /dev/tty shows. Not a
 * file, and not with -o */
function wantColor(outFile) {
  if(outFile || process.env.NO_COLOR) return false;
  if(process.stdout.isTTY) return true;

  try {
    if(!fstatSync(1).isFIFO()) return false;

    closeSync(openSync('/dev/tty', 'r'));
    return true;
  } catch(e) {
    return false;
  }
}

function main(args) {
  let mode = '', top = 10, strip = false, inline = false, stream = false, keys = false, flags = false, nodeNames = false, numberBranches = false, keepLayout = false, heredoc = false, procsubst = false, append = false, dollarQuotes = false, indent = 2, outFile = '', input = '-', color = null;

  for(let i = 0; i < args.length; i++)
    switch(args[i]) {
      case '-b': mode = 'b'; break;
      case '-j': mode = 'j'; break;
      case '-d': mode = 'd'; break;
      case '-s': mode = 's'; break;
      case '-t': mode = 't'; break;
      case '--stats': mode = 'stats'; break;
      case '--stats=json': mode = 'stats-json'; break;
      case '--top': top = +args[++i]; break;
      case '-k': mode = 'd', keys = true; break;
      case '-f':
      case '--show-flags': flags = true; break;
      case '--node-names': nodeNames = true; break;
      case '--node-names=column': nodeNames = 'column'; break;
      case '--layout': keepLayout = true; break;
      case '--heredoc': mode = 's', heredoc = true; break;
      case '--procsubst': mode = 's', procsubst = true; break;
      case '--append': mode = 's', append = true; break;
      case '--dollar-quotes': mode = 's', dollarQuotes = true; break;
      case '--number-branches': numberBranches = true; break;
      case '-P': strip = true; break;
      case '-I': inline = true; break;
      case '-T': mode = 'b', stream = true; break;
      case '-m': indent = null; break;
      case '-w': indent = +args[++i]; break;
      case '-o': outFile = args[++i]; break;
      case '--color': color = true; break;
      case '--no-color': color = false; break;
      case '-h':
      case '--help': writeAll('', enc.encode(HELP)); return;
      default:
        if(args[i].length > 1 && args[i][0] == '-') throw new UsageError(`unknown option ${args[i]}`);

        input = args[i];
    }

  if(!outFile && args.includes('-o')) throw new UsageError('-o needs a file name');
  if(Number.isNaN(indent)) throw new UsageError('-w needs a number');
  if(!(top > 0)) throw new UsageError('--top needs a number above 0');

  /* shish reads the input itself */
  if(mode == 't') return trace(input, outFile);

  let data = readAll(input);
  const isBin = isBinary(data);
  const isScript = !isBin && !isJSON(data);

  const source = isScript ? data : null;

  if(isScript) data = parseScript(data, keepLayout, input);

  if(!mode) mode = isBin ? 'j' : 's';

  /* the writers name the node it cannot write, the script says where it is */
  const located = write => (...args) => {
    try {
      return write(...args);
    } catch(e) {
      const at = e.node && extensionPosition(e.node, source);

      if(at) e.message = `${at}: ${e.message}`;
      /* shparse knows stdin by no name */
      if(at && /^\d/.test(at)) e.message = `${input}:${e.message}`;

      throw e;
    }
  };
  const binary = located(toBinary), streamed = located(toStream);

  if(mode == 'stats' || mode == 'stats-json') {
    const s = stats(isBin ? toJSON(data) : read(data), isBin ? blobInfo(data) : {});

    writeAll(outFile, enc.encode(mode == 'stats' ? formatStats(s, { top }) : stringify(s, indent) + '\n'));
  } else if(mode == 'd') {
    const bin = isBin ? data : stream ? streamed(read(data), strip) : binary(read(data), strip, inline);

    writeAll(outFile, enc.encode(dump(bin, { keys, flags, nodeNames, numberBranches, color: color ?? wantColor(outFile) })));
  } else if(mode == 's') {
    let tree = isBin ? toJSON(data) : read(data);

    if(append) tree = appendToAssign(tree);
    if(dollarQuotes) tree = dollarQuoteToPrintf(tree);
    /* the pipes first: a here-string may hold the path of one */
    if(procsubst) tree = procsubstToFifo(tree);
    const text = print(heredoc ? herestringToHeredoc(tree) : tree, keepLayout ? layout() : {});

    writeAll(outFile, enc.encode(text + '\n'));
  } else if(mode == 'j') {
    if(!isBin && !isScript) throw new Error('not a binary AST');

    const text = stringify(isBin ? toJSON(data) : read(data), indent);

    writeAll(outFile, enc.encode(text + '\n'));
  } else {
    if(isBin) throw new Error('input is a binary AST already');

    writeAll(outFile, stream ? streamed(read(data), strip) : binary(read(data), strip, inline));
  }
}

try {
  main(process.argv.slice(2));
} catch(e) {
  process.stderr.write(`shast: ${e.message}\n`);

  if(e instanceof UsageError) {
    process.stderr.write('try "shast.js --help"\n');
    process.exit(2);
  }

  process.exit(1);
}
