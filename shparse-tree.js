#!/usr/bin/env bun
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync, unlinkSync } from 'node:fs';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { randomUUID } from 'node:crypto';

// --- Input Handling (File or STDIN) ---
function getScriptContent() {
  const arg = process.argv[2];
  if (!arg || arg === '-') {
    return readFileSync(0, 'utf-8'); // fd 0 is stdin
  }
  return readFileSync(arg, 'utf-8');
}

const script = getScriptContent();
if (!script.trim()) {
  console.error('Error: No script content provided.');
  console.error('Usage: bun shparse-tree.js [file.sh | -]');
  process.exit(1);
}

// --- Temp files for input and output redirection ---
const id = randomUUID();
const inputTmp = join(tmpdir(), `shparse-in-${id}.sh`);
const outputTmp = join(tmpdir(), `shparse-out-${id}.json`);

try {
  console.log(`\x1b[1m\x1b[32mRunning shparse2ast via shell redirection...\x1b[0m`);
  
  // Write script content to temp input file
  writeFileSync(inputTmp, script, 'utf-8');

  // Launch via sh -c to let the shell handle stdout redirection entirely
  const result = spawnSync('sh', ['-c', `shparse2ast < "${inputTmp}" > "${outputTmp}"`], {
    encoding: 'utf-8'
  });

  if (result.error || result.status !== 0) {
    console.error('Error running shparse2ast:');
    console.error(result.stderr || result.error?.message);
    process.exit(1);
  }

  console.log(`\x1b[1m\x1b[32mReading AST from temporary file...\x1b[0m`);
  const fileContent = readFileSync(outputTmp, 'utf-8');

  let ast;
  try {
    ast = JSON.parse(fileContent);
  } catch (err) {
    console.error('Failed to parse JSON output from temp file:', err.message);
    process.exit(1);
  }

  // --- Pretty Printer with Color Scheme ---
  function prettyPrintAst(node, prefix = '', isLast = true) {
    if (Array.isArray(node)) {
      node.forEach((item, index) => {
        prettyPrintAst(item, prefix, index === node.length - 1);
      });
      return;
    }
    if (!node || typeof node !== 'object') return;

    const dimGray = '\x1b[90m';
    const reset = '\x1b[0m';
    
    const connector = dimGray + (isLast ? '└── ' : '├── ') + reset;
    const childPrefix = prefix + dimGray + (isLast ? '    ' : '│   ') + reset;

    // Bright Magenta + Bold for node kinds
    let desc = node.kind ? `\x1b[1m\x1b[95m${node.kind}\x1b[0m` : 'node';
    
    const extra = [];
    if (node.name) extra.push(`name="${node.name}"`);
    if (node.stra) extra.push(`stra="${node.stra}"`);
    if (extra.length) {
      // Bright Cyan for inline attributes
      desc += ` \x1b[96m(${extra.join(', ')})\x1b[0m`;
    }

    console.log(prefix + connector + desc);

    const keys = Object.keys(node).filter(k => k !== 'kind' && k !== 'loc' && k !== 'range');
    keys.forEach((key, index) => {
      const val = node[key];
      const subIsLast = index === keys.length - 1;
      // Bright Yellow for keys
      const keyLabel = `\x1b[93m${key}\x1b[0m`;
      const subConnector = dimGray + (subIsLast ? '└── ' : '├── ') + reset;

      if (val !== null && typeof val === 'object') {
        console.log(childPrefix + subConnector + keyLabel + ':');
        prettyPrintAst(val, childPrefix + dimGray + (subIsLast ? '    ' : '│   ') + reset, true);
      } else {
        console.log(childPrefix + subConnector + `${keyLabel}: ${val}`);
      }
    });
  }

  // --- Run ---
  console.log(`\x1b[1m\x1b[32mAST Tree View (via shparse2ast):\x1b[0m\n`);
  prettyPrintAst(ast);

} finally {
  // Clean up temporary files
  try { unlinkSync(inputTmp); } catch {}
  try { unlinkSync(outputTmp); } catch {}
}