// the interactive shell under web/wasi-host.js: what the terminal shows after scripted keys.
// needs build/wasi-tty/shish-web.wasm (cfg-wasi-web), skipped without it.
import { test, expect } from "bun:test";
import { have, session, live, screen } from "./wasi-host-tty-lib.js";

const UP = "\x1b[A",
  LEFT = "\x1b[D",
  ESC = "\x1b",
  ctrlA = "\x01",
  ctrlC = "\x03",
  ctrlD = "\x04",
  BS = "\x7f";
const t = (name, fn) => test.skipIf(!have)(name, fn);

t("type a command: the screen shows prompt, command and output", async () => {
  const r = await session(["echo hi\n", ctrlD]);
  expect(r.screen.slice(0, 2)).toEqual(["$ echo hi", "hi"]);
});

t("backspace erases the last character", async () => {
  const r = await session([`echoo${BS} hi\n`, ctrlD]);
  expect(r.screen.slice(0, 2)).toEqual(["$ echo hi", "hi"]);
});

t("cursor left, then insert in the middle", async () => {
  const r = await session([`echo ac${LEFT}b\n`, ctrlD]);
  expect(r.screen.slice(0, 2)).toEqual(["$ echo abc", "abc"]);
});

t("Ctrl-A goes to the start of the line", async () => {
  const r = await session([`cho hi${ctrlA}e\n`, ctrlD]);
  expect(r.screen.slice(0, 2)).toEqual(["$ echo hi", "hi"]);
});

t("history: Up recalls the previous commands", async () => {
  const r = await session(["echo one\n", "echo two\n", `${UP}${UP}\n`, `${UP}\n`, ctrlD]);
  expect(r.screen.filter(l => !l.startsWith("$"))).toEqual(["one", "two", "one", "one"]);
});

t("Ctrl-C at the prompt discards the line", async () => {
  const r = await session(["echo no", ctrlC, "echo yes\n", ctrlD]);
  expect(r.screen.filter(l => !l.startsWith("$"))).toEqual(["yes"]);
});

t("Tab completes a file name", async () => {
  const r = await session(["cat /etc/mo\t\n", ctrlD], { init: { "/etc/motd": "hello\n" } });
  expect(r.screen).toContain("hello");
});

t("read takes a line typed with editing", async () => {
  const r = await session(["read x\n", `abd${BS}c\n`, "echo got $x\n", ctrlD]);
  expect(r.screen).toContain("got abc");
});

t("cat with no file reads the terminal until Ctrl-D", async () => {
  const r = await session(["cat\n", "line1\n", ctrlD, "echo done\n", ctrlD]);
  /* cat reads through the shell's line editor (continuation prompt), then prints the line */
  expect(r.screen.slice(0, 5)).toEqual(["$ cat", "> line1", "line1", "> EOF", "$ echo done"]);
  expect(r.screen).toContain("done");
});

t("Ctrl-D at an empty prompt ends the shell", async () => {
  const r = await session([ctrlD]);
  expect(r.rc).toBe(0);
  expect(r.screen.at(-1)).toBe("$ EOF");
});

t("vi mode: Escape, move, delete", async () => {
  const r = await session(["set -o vi\n", `echo ab${ESC}hx\n`, ctrlD]);
  expect(r.screen).toContain("b");
});

t("a resize redraws the line being edited once, the command still runs", async () => {
  const r = await live([[300, "echo ab"], [200, { resize: [24, 60] }], [200, "\n"], [200, ctrlD]]);
  expect(r.screen.slice(0, 2)).toEqual(["$ echo ab", "ab"]);
  expect(r.text).toContain("\x1b[2K"); /* the row was erased and drawn again */
  const plain = await live([[300, "echo ab"], [200, "\n"], [200, ctrlD]]);
  expect(plain.text).not.toContain("\x1b[2K");
});

t("a resize between commands: the size follows", async () => {
  const r = await live([[300, { resize: [30, 100] }], [200, "echo $LINES $COLUMNS\n"], [200, ctrlD]]);
  expect(r.screen).toContain("30 100");
});
