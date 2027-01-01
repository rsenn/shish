#!/usr/bin/env node
/**
 * maywrite.js - CLI: is a shell script provably read-only?
 *
 * Usage:
 *   maywrite.js [-c SCRIPT]... [FILE]...
 *   maywrite.js          # reads {"command": "..."} JSON lines from stdin
 *
 * Output: one JSON line per input:
 *   {"call":N,"verdict":"read-only"|"may-write","writes":[...]}
 *
 * Exit: 0 all read-only, 1 some may-write, 2 error
 */

import { analyze } from "./maywrite/analyze.js";
import { spawn } from "node:child_process";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, resolve } from "node:path";

const __filename = fileURLToPath(import.meta.url);
const __dirname = dirname(__filename);

function findShparse() {
  if (process.env.SHPARSE) return process.env.SHPARSE;
  // Try PATH
  return "shparse";
}

function parseWithShparse(script, shparsePath) {
  return new Promise((resolve, reject) => {
    const proc = spawn(shparsePath, ["-r", "both"], {
      stdio: ["pipe", "pipe", "pipe"]
    });
    let stdout = "";
    let stderr = "";
    proc.stdout.on("data", d => stdout += d);
    proc.stderr.on("data", d => stderr += d);
    proc.stdin.write(script);
    proc.stdin.end();
    proc.on("close", code => {
      if (code !== 0) {
        reject(new Error(`shparse exited ${code}: ${stderr}`));
        return;
      }
      try {
        const ast = JSON.parse(stdout);
        resolve(ast);
      } catch (e) {
        reject(new Error(`shparse output not valid JSON: ${e.message}`));
      }
    });
    proc.on("error", e => reject(new Error(`spawn shparse failed: ${e.message}`)));
  });
}

function readInput(file) {
  if (file === "-") return readFileSync(0, "utf-8");
  return readFileSync(file, "utf-8");
}

async function processScript(script, callNum, shparsePath) {
  try {
    const ast = await parseWithShparse(script, shparsePath);
    const result = analyze(ast);
    return {
      call: callNum,
      verdict: result.verdict,
      writes: result.writes
    };
  } catch (e) {
    // Parse error -> may-write
    return {
      call: callNum,
      verdict: "may-write",
      writes: [{
        line: 0,
        column: 0,
        what: "parse",
        why: e.message
      }]
    };
  }
}

async function main() {
  const args = process.argv.slice(2);
  const scripts = [];
  let i = 0;

  while (i < args.length) {
    if (args[i] === "-c") {
      i++;
      if (i >= args.length) {
        console.error("maywrite: -c requires an argument");
        process.exit(2);
      }
      scripts.push(args[i]);
      i++;
    } else {
      break;
    }
  }

  const files = args.slice(i);
  const shparsePath = findShparse();

  let callNum = 0;
  let anyMayWrite = false;
  let hadError = false;

  // Process -c scripts
  for (const script of scripts) {
    callNum++;
    const result = await processScript(script, callNum, shparsePath);
    console.log(JSON.stringify(result));
    if (result.verdict === "may-write") anyMayWrite = true;
  }

  // Process files
  for (const file of files) {
    callNum++;
    let script;
    try {
      script = readInput(file);
    } catch (e) {
      console.log(JSON.stringify({
        call: callNum,
        verdict: "may-write",
        writes: [{ line: 0, column: 0, what: "read", why: e.message }]
      }));
      anyMayWrite = true;
      hadError = true;
      continue;
    }
    const result = await processScript(script, callNum, shparsePath);
    console.log(JSON.stringify(result));
    if (result.verdict === "may-write") anyMayWrite = true;
  }

  // If no -c and no files, read stdin JSON lines
  if (scripts.length === 0 && files.length === 0) {
    const stdin = readFileSync(0, "utf-8");
    const lines = stdin.trim().split("\n").filter(l => l.trim());
    for (const line of lines) {
      callNum++;
      try {
        const parsed = JSON.parse(line);
        const script = parsed.command || parsed.script || "";
        const result = await processScript(script, callNum, shparsePath);
        console.log(JSON.stringify(result));
        if (result.verdict === "may-write") anyMayWrite = true;
      } catch (e) {
        console.log(JSON.stringify({
          call: callNum,
          verdict: "may-write",
          writes: [{ line: 0, column: 0, what: "input", why: e.message }]
        }));
        anyMayWrite = true;
        hadError = true;
      }
    }
  }

  if (hadError) process.exit(2);
  process.exit(anyMayWrite ? 1 : 0);
}

main().catch(e => {
  console.error("maywrite:", e.message);
  process.exit(2);
});