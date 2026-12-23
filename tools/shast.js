/* shast.js - convert a shish AST between its JSON and binary forms
 *
 *   shast.js [-b | -j | -d | -k] [-P] [-I] [-m | -w N] [-o FILE] [FILE | -]
 *
 *   -b      JSON -> binary AST        (default for JSON input)
 *   -j      binary AST -> JSON        (default for binary input)
 *   -d      dump: offset, bytes and meaning of every frame of the binary AST,
 *           like objdump -d (JSON input is converted first)
 *   -k      like -d, every value as key=value
 *   -P      leave the positions out of the binary AST
 *   -I      strings inline in the binary AST, no atom table
 *   -m      minified JSON output      -w N   indent width (default 2)
 *   -o FILE write to FILE instead of stdout
 *
 * The input kind is told by the magic, so the two directions need no
 * option unless the default is not wanted. A binary AST made here is
 * byte-identical to the one "shparse -S" makes from the same script, and
 * "shish FILE" runs it without parsing. Runs on qjsm, node, bun and deno
 * (deno needs --import-map for the bare names); a browser uses
 * shast-lib.js directly.
 */

import { closeSync, fstatSync, openSync, readFileSync, readSync, writeFileSync, writeSync } from 'fs';
import process from 'process';
import { isBinary, toBinary, toJSON, dump } from './shast-lib.js';

const enc = new TextEncoder(), dec = new TextDecoder();

const HELP = `usage: shast.js [-b | -j | -d | -k] [-P] [-I] [-m | -w N] [--color | --no-color]
                [-o FILE] [FILE | -]
       shast.js -h | --help

Convert a shish syntax tree between its two forms:

  JSON    what "shparse" prints; easy to read, to diff and to transform
  binary  what "shparse -S" writes; "shish FILE" runs it without parsing
          and "shformat FILE" prints it as script text. It starts with the
          magic bytes 00 41 53 54 02 ("\\0AST\\2"), which no script text does

FILE is the input, "-" or no FILE reads standard input. The kind of the
input is told by the magic, so the direction needs no option: a binary AST
becomes JSON, anything else is taken as JSON and becomes a binary AST.

Modes (the last one given wins):
  -b        JSON -> binary AST. The result is byte-identical to what
            "shparse -S" writes for the same script
  -j        binary AST -> JSON, the same document "shparse -D" prints
  -d        dump a binary AST, like objdump -d: offset from the start of the
            blob, the bytes of one frame, and what the frame means. The
            frames are the magic, the root field, the atom table and then
            the lists, children before their parent: a count, followed by
            one record per node. A reference is shown as @offset, the
            offset of the list it points at. The "list", "cmds" or
            "body" of a node, and the vars, args and rdir of a simple
            command, follow their record directly, as do the two branches
            of a binary node, the word of a parameter expansion or redirect, the pipeline of a not or time, the word of a case,
            the pats of a case item, the test of a loop, and the test, cmd0 and
            cmd1 of an if (as a list). A list is shown as the
            union node member holding it, like .cmds[2]. Flag bits are
            shown by name. Offsets are decimal, bytes octal (those of a
            string literal as yellow characters on grey, the length on purple), each LEB128 number
            in a colour of its own. In the first number of a record the low two
            digits are the kind, the rest the flags (red); the flag bits are (those of the record as name,loc), strings bare,
            positions as line:column @offset. Names
            are indented by their nesting. In colour, the count byte of
            the lists of each command has a colour of its own, shared by the words that
            belong to it; flags are red, strings yellow,
            numbers other than offsets cyan
            JSON input is converted to binary first
  -k        like -d, but every value as key=value:
              string  flags=8[has_loc] flag=0x2 stra=#0 "a" loc=1:6 offset=5
            instead of
              string  flags=8[has_loc] SQUOTED "a" 1:6 @5

Options:
  -P        leave the positions out of a binary AST (also with -d on JSON),
            as "shparse -S -P" does
  -I        write the strings inside their records instead of an atom
            table, as "shparse -I" does; the magic is then "\\0AST\\3".
            Reading needs no option
  -m        minified JSON output, on one line
  -w N      indent JSON output by N spaces (default 2)
  -o FILE   write to FILE instead of standard output
  --color, --no-color
            -d colours each field: its bytes and the name of the key
            that describes it (not its value) get the same colour.
            The default is colour when standard output is a terminal, or
            a pipe (a pager: shast.js -d | less -R) and /dev/tty can be
            opened, that is the process has a terminal; never with -o or
            when NO_COLOR is set
  -h, --help  this text

Examples:
  shparse script.sh | shast.js -o script.ast     script text -> binary
  shast.js -j script.ast | jq '...' | shast.js -o new.ast
                                                 transform a tree and run it
  shish new.ast
  shast.js -d script.ast                         look at the bytes
  shast.js -j -m script.ast | wc -c              size of the JSON

The JSON must have the shape "shparse" writes: node objects with "kind",
the fields of that kind, and "loc"/"range" when positions are wanted. An
empty double-quoted chunk next to a double-quoted substitution ("$x") is
not in the JSON and is put back. Positions given as "line:col" or
"file:line:col" are stored; "range" adds the byte offset.

Limits:
  - numbers above 2^53 lose precision (JSON.parse)
  - strings that are not valid UTF-8 do not survive the JSON
  - a node of an unknown kind is an error, not skipped

Exit status: 0 on success, 1 on an input error (not an AST, truncated,
unknown node kind), 2 on a bad option.

Runs on qjsm, node, bun and deno (deno needs --import-map for the bare
names). The conversion itself is in shast-lib.js, which a browser can use.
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
      if(e.code != 'EAGAIN') throw e;
    }
}

class UsageError extends Error {}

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
  let mode = '', strip = false, inline = false, keys = false, indent = 2, outFile = '', input = '-', color = null;

  for(let i = 0; i < args.length; i++)
    switch(args[i]) {
      case '-b': mode = 'b'; break;
      case '-j': mode = 'j'; break;
      case '-d': mode = 'd'; break;
      case '-k': mode = 'd', keys = true; break;
      case '-P': strip = true; break;
      case '-I': inline = true; break;
      case '-m': indent = 0; break;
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

  const data = readAll(input);
  const isBin = isBinary(data);

  if(!mode) mode = isBin ? 'j' : 'b';

  if(mode == 'd') {
    const bin = isBin ? data : toBinary(JSON.parse(dec.decode(data)), strip, inline);

    writeAll(outFile, enc.encode(dump(bin, { keys, color: color ?? wantColor(outFile) })));
  } else if(mode == 'j') {
    if(!isBin) throw new Error('not a binary AST');

    const text = JSON.stringify(toJSON(data), null, indent || undefined);

    writeAll(outFile, enc.encode(text + '\n'));
  } else {
    if(isBin) throw new Error('input is a binary AST already');

    writeAll(outFile, toBinary(JSON.parse(dec.decode(data)), strip, inline));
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
