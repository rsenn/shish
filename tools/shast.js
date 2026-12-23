/* shast.js - convert a shish AST between its JSON and binary forms
 *
 *   shast.js [-b | -j | -d] [-P] [-m | -w N] [-o FILE] [FILE | -]
 *
 *   -b      JSON -> binary AST        (default for JSON input)
 *   -j      binary AST -> JSON        (default for binary input)
 *   -d      dump: offset, bytes and meaning of every frame of the binary AST,
 *           like objdump -d (JSON input is converted first)
 *   -P      leave the positions out of the binary AST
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

import { readFileSync, readSync, writeFileSync, writeSync } from 'fs';
import process from 'process';
import { MAGIC, toBinary, toJSON, dump } from './shast-lib.js';

const enc = new TextEncoder(), dec = new TextDecoder();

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

function main(args) {
  let mode = '', strip = false, indent = 2, outFile = '', input = '-';

  for(let i = 0; i < args.length; i++)
    switch(args[i]) {
      case '-b': mode = 'b'; break;
      case '-j': mode = 'j'; break;
      case '-d': mode = 'd'; break;
      case '-P': strip = true; break;
      case '-m': indent = 0; break;
      case '-w': indent = +args[++i]; break;
      case '-o': outFile = args[++i]; break;
      default: input = args[i];
    }

  const data = readAll(input);
  const isBin = MAGIC.every((b, i) => data[i] == b);

  if(!mode) mode = isBin ? 'j' : 'b';

  if(mode == 'd') {
    const bin = isBin ? data : toBinary(JSON.parse(dec.decode(data)), strip);

    writeAll(outFile, enc.encode(dump(bin)));
  } else if(mode == 'j') {
    if(!isBin) throw new Error('not a binary AST');

    const text = JSON.stringify(toJSON(data), null, indent || undefined);

    writeAll(outFile, enc.encode(text + '\n'));
  } else {
    if(isBin) throw new Error('input is a binary AST already');

    writeAll(outFile, toBinary(JSON.parse(dec.decode(data)), strip));
  }
}

try {
  main(process.argv.slice(2));
} catch(e) {
  process.stderr.write(`shast: ${e.message}\n`);
  process.exit(1);
}
