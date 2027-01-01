/**
 * Command classification tables and by-argument check functions for maywrite.
 */

import { readFileSync } from "node:fs";

const NEVER_WRITE = new Set([
  "[", "test", "true", "false", ":", "echo", "printf", "cat", "cut", "grep",
  "head", "tail", "wc", "nl", "paste", "tr", "ls", "stat", "readlink",
  "realpath", "basename", "dirname", "id", "uname", "seq", "expr", "which",
  "type", "pwd", "sleep", "times", "wait", "jobs", "dirs", "help", "digest",
  "free", "ps", "uptime", "vmstat", "pgrep"
]);

const SHELL_STATE = new Set([
  "cd", "pushd", "popd", "export", "readonly", "local", "unset", "set",
  "shift", "getopts", "read", "break", "continue", "return", "exit",
  "umask"
]);

const BY_ARGUMENT = new Set([
  "sed", "sort", "uniq", "find", "awk", "date", "hostname",
  "command", "env", "xargs", "timeout", "exec",
  "compress", "uncompress", "tar"
]);

const ALWAYS_MAY_WRITE = new Set([
  "cp", "mv", "rm", "rmdir", "mkdir", "mkfifo", "mktemp", "touch", "ln",
  "link", "unlink", "chmod", "chown", "chgrp", "tee", "split", "fetch",
  "kill", "pkill", "skill", "snice", "ulimit",
  "eval", ".", "source", "trap", "alias", "fc", "hash", "history",
  "dump", "fdtable"
]);

export function classify(name) {
  if (NEVER_WRITE.has(name)) return "never-write";
  if (SHELL_STATE.has(name)) return "shell-state";
  if (BY_ARGUMENT.has(name)) return "by-arg";
  if (ALWAYS_MAY_WRITE.has(name)) return "may-write";
  return "unknown";
}

function getLiteralStringValue(argNode) {
  if (!argNode || !argNode.list || argNode.list.length !== 1) return null;
  const part = argNode.list[0];
  if (part && part.kind === "string") return part.stra;
  return null;
}

export function checkSed(args) {
  // sed: options in -n -e -E -r -s -u -z; no w, W, e command or s///w, s///e flag; no -f
  const validOpts = new Set(["-n", "-e", "-E", "-r", "-s", "-u", "-z"]);
  let hasScript = false;
  for (let i = 0; i < args.length; i++) {
    const val = getLiteralStringValue(args[i]);
    if (val === null) return false;
    if (val.startsWith("-")) {
      if (val === "-f" || val.startsWith("--file")) return false;
      if (val.startsWith("--")) {
        // e.g. --quiet, --silent, --regexp-extended, etc. Allow common read-only ones or reject unknown
        if (!["--quiet", "--silent", "--regexp-extended", "--null-data", "--version", "--help"].includes(val)) {
          return false;
        }
      } else {
        // cluster like -ne
        for (let j = 1; j < val.length; j++) {
          if (!validOpts.has("-" + val[j])) return false;
        }
      }
    } else {
      // program argument or script file (first non-option is script)
      if (!hasScript) {
        hasScript = true;
        // Check for w, W, e commands (standalone single letters or in script)
        // These are sed commands that write or execute
        // But we need to be careful: they could be in the script as part of a longer expression
        // For safety, check for pattern like /.../w or s/.../.../w
        if (/[wW]\s*[a-zA-Z_/-]/.test(val)) return false; // w filename
        if (/^\s*[wW]\s*$/.test(val)) return false; // just w
        if (/^\s*e\s*$/.test(val)) return false; // just e
        if (/s\/[^\/]*\/[^\/]*\/[^\s]*w/i.test(val)) return false; // s///w
        if (/s\/[^\/]*\/[^\/]*\/[^\s]*e/i.test(val)) return false; // s///e
      } else {
        // Additional operands (input files) - just skip validation
      }
    }
  }
  return true;
}

export function checkSort(args) {
  // no -o, --output, --compress-program, -T
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (val === "-o" || val === "--output" || val === "--compress-program" || val === "-T" || val.startsWith("--output=") || val.startsWith("--compress-program=") || val.startsWith("-T=")) {
      return false;
    }
  }
  return true;
}

export function checkUniq(args) {
  // at most one operand (non-option)
  let operands = 0;
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (!val.startsWith("-")) {
      operands++;
      if (operands > 1) return false;
    }
  }
  return true;
}

export function checkFind(args) {
  // no -delete -exec -execdir -ok -okdir -fprint -fprint0 -fprintf -fls
  const forbidden = new Set(["-delete", "-exec", "-execdir", "-ok", "-okdir", "-fprint", "-fprint0", "-fprintf", "-fls"]);
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (forbidden.has(val)) return false;
  }
  return true;
}

export function checkAwk(args) {
  // no -f; program has no >, |, system
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (val === "-f" || val.startsWith("--file")) return false;
    if (!val.startsWith("-")) {
      // program string
      if (val.includes(">") || val.includes("|") || /\bsystem\s*\(/.test(val)) {
        return false;
      }
    }
  }
  return true;
}

export function checkDate(args) {
  // no -s, --set; no operand but +FORMAT
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (val === "-s" || val === "--set" || val.startsWith("--set=")) return false;
    if (!val.startsWith("-") && !val.startsWith("+")) {
      return false; // non-format operand not allowed
    }
  }
  return true;
}

export function checkHostname(args) {
  // no operand, no -F
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (val === "-F" || !val.startsWith("-")) return false;
  }
  return true;
}

export function checkCompress(args) {
  // -c with optional input file(s) anywhere
  let hasC = false;
  const vals = [];
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    vals.push(val);
    if (val === "-c" || val === "--stdout" || val === "--to-stdout") hasC = true;
    else if (val.startsWith("-")) {
      if (!val.includes("c")) return false;
      else hasC = true;
    }
  }
  return hasC;
}

export function checkTar(args) {
  // -t with options from a list
  let hasT = false;
  for (const arg of args) {
    const val = getLiteralStringValue(arg);
    if (val === null) return false;
    if (val.startsWith("-")) {
      if (val.includes("t") || val === "--list") hasT = true;
      if (val.includes("f") || val === "--file") {
        // file is read for -t
      }
      if (val.includes("c") || val.includes("r") || val.includes("u") || val.includes("d") || val === "--create") {
        return false; // writing tar operations
      }
    }
  }
  return hasT;
}

export function checkCommand(args, analyzeSubAst) {
  // command run must be read-only by table; command -v / -V
  if (args.length === 0) return true;
  const first = getLiteralStringValue(args[0]);
  if (first === "-v" || first === "-V") return true;
  // If subcommand, construct a dummy simple_command ast or check
  return false; // conservative for now unless sub-command checked
}

export function verifyAllBuiltinsClassified(mapPath) {
  const content = readFileSync(mapPath, "utf-8");
  const lines = content.split("\n");
  const unclassified = [];
  for (const line of lines) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith("#")) continue;
    const parts = trimmed.split(/\s+/);
    const name = parts[0];
    if (classify(name) === "unknown") {
      unclassified.push(name);
    }
  }
  if (unclassified.length > 0) {
    throw new Error(`Unclassified builtins in builtins.map: ${unclassified.join(", ")}`);
  }
  return true;
}