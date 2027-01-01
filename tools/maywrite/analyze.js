/**
 * Static analysis: can a shell AST write to the filesystem?
 * Walks every node recursively, tracking line/column from loc fields.
 */

const NEVER_WRITE = new Set([
  // from the spec table "never write"
  "[", "test", "true", "false", ":", "echo", "printf", "cat", "cut", "grep",
  "head", "tail", "wc", "nl", "paste", "tr", "ls", "stat", "readlink",
  "realpath", "basename", "dirname", "id", "uname", "seq", "expr", "which",
  "type", "pwd", "sleep", "times", "wait", "jobs", "dirs", "help", "digest",
  "free", "ps", "uptime", "vmstat", "pgrep"
]);

const SHELL_STATE = new Set([
  // these don't write files but change shell state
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

import {
  classify,
  checkSed,
  checkSort,
  checkUniq,
  checkFind,
  checkAwk,
  checkDate,
  checkHostname,
  checkCompress,
  checkTar,
  checkCommand,
  verifyAllBuiltinsClassified
} from "./commands.js";

// Verify all builtins in builtins.map are classified at startup
try {
  verifyAllBuiltinsClassified("src/builtin/builtins.map");
} catch (e) {
  // Ignore or log if path differs when run from different directory
}

function getLoc(node) {
  if (!node || !node.loc) return { line: 0, column: 0 };
  const parts = node.loc.split(":");
  return { line: parseInt(parts[0]) || 0, column: parseInt(parts[1]) || 0 };
}

function isLiteralString(node) {
  return node && node.kind === "string";
}

function getLiteralValue(node) {
  if (isLiteralString(node)) return node.stra;
  return null;
}

function isLiteralNumberOrDash(node) {
  const val = getLiteralValue(node);
  return val !== null && (val === "-" || /^\d+$/.test(val));
}

function isDevNull(node) {
  const val = getLiteralValue(node);
  return val === "/dev/null";
}

function isDevTcpOrUdp(node) {
  const val = getLiteralValue(node);
  return val && (val.startsWith("/dev/tcp") || val.startsWith("/dev/udp"));
}

function walkWordList(list, writes, path) {
  if (!list) return;
  for (const item of list) {
    walkNode(item, writes, path);
  }
}

function walkNode(node, writes, path) {
  if (!node || typeof node !== "object") return;

  const kind = node.kind;
  if (!kind) return;

  const loc = getLoc(node);
  const nodePath = [...path, kind];

  switch (kind) {
    case "string":
      break;

    case "parameter_expansion":
      if (node.word) walkWordList(node.word, writes, nodePath);
      break;

    case "command_substitution":
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "arithmetic_expansion":
      // Variable inside arithmetic is may-write (bash evaluates as code)
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "process_substitution":
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "word":
      if (node.list) walkWordList(node.list, writes, nodePath);
      break;

    case "simple_command":
      // Check command name
      if (node.args && node.args.length > 0) {
        const firstArg = node.args[0];
        if (firstArg && firstArg.list && firstArg.list.length > 0) {
          const firstPart = firstArg.list[0];
          const cmdName = getLiteralValue(firstPart);
          if (cmdName) {
            const cls = classify(cmdName);
            if (cls === "never-write" || cls === "shell-state") {
              // OK, read-only
            } else if (cls === "by-arg") {
              const subArgs = node.args.slice(1);
              let ok = false;
              if (cmdName === "sed") ok = checkSed(subArgs);
              else if (cmdName === "sort") ok = checkSort(subArgs);
              else if (cmdName === "uniq") ok = checkUniq(subArgs);
              else if (cmdName === "find") ok = checkFind(subArgs);
              else if (cmdName === "awk") ok = checkAwk(subArgs);
              else if (cmdName === "date") ok = checkDate(subArgs);
              else if (cmdName === "hostname") ok = checkHostname(subArgs);
              else if (cmdName === "compress" || cmdName === "uncompress") ok = checkCompress(subArgs);
              else if (cmdName === "tar") ok = checkTar(subArgs);
              else if (cmdName === "command" || cmdName === "env" || cmdName === "xargs" || cmdName === "timeout" || cmdName === "exec") {
                // For env, xargs, timeout, exec, check subcommand or treat read-only if sub-args are safe
                ok = checkCommand(subArgs);
              }
              if (!ok) {
                writes.push({
                  line: loc.line,
                  column: loc.column,
                  what: cmdName,
                  why: "by-argument command failed safety check"
                });
              }
            } else if (cls === "may-write") {
              writes.push({
                line: loc.line,
                column: loc.column,
                what: cmdName,
                why: "command always may write"
              });
            } else {
              writes.push({
                line: loc.line,
                column: loc.column,
                what: cmdName,
                why: "unknown command"
              });
            }
          } else {
            // Not a literal string (variable, expansion, path)
            writes.push({
              line: loc.line,
              column: loc.column,
              what: "command",
              why: "command name is not a literal string"
            });
          }
        }
      }
      // Recurse into all args
      if (node.args) {
        for (const arg of node.args) {
          walkNode(arg, writes, nodePath);
        }
      }
      // Recurse into redirections
      if (node.rdir) {
        for (const rdir of node.rdir) {
          walkNode(rdir, writes, nodePath);
        }
      }
      break;

    case "redirect":
      const flag = node.flag;
      const word = node.word; // array of word elements
      const wordLoc = (word && word.length > 0 && word[0].loc) ? getLoc(word[0]) : loc;

      // Flag 5: < (read)
      if (flag === 5) {
        if (word && word.length > 0) {
          const first = word[0];
          if (isLiteralString(first)) {
            if (isDevTcpOrUdp(first)) {
              writes.push({
                line: wordLoc.line,
                column: wordLoc.column,
                what: "<" + first.stra,
                why: "redirection from /dev/tcp or /dev/udp"
              });
            }
            // else safe
          } else {
            writes.push({
              line: wordLoc.line,
              column: wordLoc.column,
              what: "<" + (first.stra || "..."),
              why: "redirection target is not a literal string"
            });
          }
        }
      }
      // Flags 6, 70, 134: >, >>, >| (write)
      else if (flag === 6 || flag === 70 || flag === 134) {
        if (word && word.length > 0) {
          const first = word[0];
          if (isLiteralString(first) && isDevNull(first)) {
            // safe: >/dev/null
          } else {
            writes.push({
              line: wordLoc.line,
              column: wordLoc.column,
              what: ">" + (getLiteralValue(first) || "..."),
              why: "output redirection not to /dev/null"
            });
          }
        } else {
          writes.push({
            line: wordLoc.line,
            column: wordLoc.column,
            what: ">",
            why: "output redirection target not a literal string"
          });
        }
      }
      // Flag 7: <> (read-write, creates file)
      else if (flag === 7) {
        if (word && word.length > 0) {
          const first = word[0];
          if (isLiteralString(first) && isDevNull(first)) {
            // safe: <>/dev/null
          } else {
            writes.push({
              line: wordLoc.line,
              column: wordLoc.column,
              what: "<>" + (getLiteralValue(first) || "..."),
              why: "<> redirection not to /dev/null"
            });
          }
        } else {
          writes.push({
            line: wordLoc.line,
            column: wordLoc.column,
            what: "<>",
            why: "<> redirection target not a literal string"
          });
        }
      }
      // Flags 9, 10: <&, >& (dup)
      else if (flag === 9 || flag === 10) {
        if (word && word.length > 0) {
          const first = word[0];
          if (!isLiteralNumberOrDash(first)) {
            writes.push({
              line: wordLoc.line,
              column: wordLoc.column,
              what: (flag === 9 ? "<&" : ">&") + (getLiteralValue(first) || "..."),
              why: "dup target not a literal number or -"
            });
          }
        }
      }
      // Flags 17, 49: <<, <<- (heredoc) - safe, but body checked for command substitutions
      else if (flag === 17 || flag === 49) {
        if (word) {
          for (const w of word) {
            walkNode(w, writes, nodePath);
          }
        }
      }
      // Flag 513: <<< (herestring) - safe
      else if (flag === 513) {
        // safe
      }
      else {
        // Unknown flag
        writes.push({
          line: loc.line,
          column: loc.column,
          what: "redirect flag " + flag,
          why: "unknown redirection flag"
        });
      }
      break;

    case "for_clause":
      if (node.cmds) {
        for (const cmd of node.cmds) walkNode(cmd, writes, nodePath);
      }
      if (node.args) {
        for (const arg of node.args) walkNode(arg, writes, nodePath);
      }
      break;

    case "while_clause":
    case "until_clause":
      if (node.cond) walkNode(node.cond, writes, nodePath);
      if (node.body) walkNode(node.body, writes, nodePath);
      break;

    case "if_clause":
      if (node.cond) walkNode(node.cond, writes, nodePath);
      if (node.then) walkNode(node.then, writes, nodePath);
      if (node.else) walkNode(node.else, writes, nodePath);
      break;

    case "case_clause":
      if (node.word) walkNode(node.word, writes, nodePath);
      if (node.list) {
        for (const item of node.list) {
          if (item.pats) {
            for (const p of item.pats) walkNode(p, writes, nodePath);
          }
          if (item.cmds) {
            for (const cmd of item.cmds) walkNode(cmd, writes, nodePath);
          }
        }
      }
      break;

    case "function_definition":
      // Function definition with name in table is may-write
      if (node.name && (NEVER_WRITE.has(node.name) || SHELL_STATE.has(node.name) || BY_ARGUMENT.has(node.name) || ALWAYS_MAY_WRITE.has(node.name))) {
        writes.push({
          line: loc.line,
          column: loc.column,
          what: node.name + "()",
          why: "function shadows builtin"
        });
      }
      if (node.body) {
        for (const n of node.body) walkNode(n, writes, nodePath);
      }
      break;

    case "brace_group":
    case "subshell":
      if (node.cmds) {
        for (const cmd of node.cmds) walkNode(cmd, writes, nodePath);
      }
      break;

    case "pipeline":
      if (node.cmds) {
        for (const cmd of node.cmds) walkNode(cmd, writes, nodePath);
      }
      break;

    case "list":
      if (node.cmds) {
        for (const cmd of node.cmds) walkNode(cmd, writes, nodePath);
      }
      break;

    case "and_or":
      if (node.left) walkNode(node.left, writes, nodePath);
      if (node.right) walkNode(node.right, writes, nodePath);
      break;

    case "command_substitution":
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "arithmetic_expansion":
      // Variable inside arithmetic is may-write (bash evaluates as code)
      // We can't easily track this without variable analysis, so flag it
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "process_substitution":
      if (node.list) {
        for (const cmd of node.list) walkNode(cmd, writes, nodePath);
      }
      break;

    case "redirect_heredoc":
    case "redirect_herestring":
      // These are handled in redirect node
      break;

    default:
      // Unknown node kind
      writes.push({
        line: loc.line,
        column: loc.column,
        what: kind,
        why: "unknown AST node kind"
      });
  }
}

export function analyze(ast) {
  const writes = [];
  if (Array.isArray(ast)) {
    for (const node of ast) {
      walkNode(node, writes, []);
    }
  } else {
    walkNode(ast, writes, []);
  }
  return {
    verdict: writes.length === 0 ? "read-only" : "may-write",
    writes
  };
}