# tools/dryrun.js: changes of a script, found in the WASI build without touching the files
. "$(dirname "$0")/common.sh"

top=$(cd "$(dirname "$0")/.." && pwd)
wasm=${SHISH_WASM:-$top/build/wasm32-unknown-wasi/shish.wasm}

# needs qjsm (modules vfs, fs) and a WASI build with ENABLE_TRACE and the file builtins
if ! command -v qjsm >/dev/null 2>&1 || test ! -f "$wasm" ||
   ! grep -q 'ENABLE_TRACE[^=]*=ON' "$(dirname "$wasm")/CMakeCache.txt" 2>/dev/null; then
  echo "dryrun: skipped, no qjsm or no trace-enabled $wasm"
  summary
  exit
fi

d=${TMPDIR:-/tmp}/dryrun.$$
mkdir -p "$d/sub"
trap 'rm -rf "$d"' EXIT
printf 'a\nfoo\nb\nfoo\n' >"$d/main.c"
echo x >"$d/sub/old"
echo k >"$d/sub/keep"

dry() {
  SHISH_WASM=$wasm qjsm "$top/tools/dryrun.js" -C "$d" "$@"
}

out=$(dry -c 'echo hello >notes; sed -i s/foo/bar/ main.c; rm -r sub')
assert_match "$out" '*"status":"ok"*' "builtins only is ok"
assert_match "$out" '*"op":"write","path":"*/notes","content":"hello\\n"*' "a new file is a write"
assert_match "$out" '*"old_string":"a\\nfoo\\nb\\n","new_string":"a\\nbar\\nb\\n"},{"old_string":"foo\\n"*' "each old_string is unique"
assert_match "$out" '*"op":"delete","path":"*/sub/old"*' "a removed file is a delete"
assert_equal "$(cat "$d/main.c" "$d/sub/old")" "$(printf 'a\nfoo\nb\nfoo\nx')" "the directory is not written"

out=$(dry -c 'cat main.c; ls sub')
assert_match "$out" '*"status":"ok"*"changes":\[\]*' "reading changes nothing"

out=$(dry -c 'echo 1 >f' -c 'cat f; echo 2 >>f')
assert_match "$out" '*"stdout":"1\\n"*"old_string":"1\\n","new_string":"1\\n2\\n"*' "a later call sees the earlier ones"

for script in \
  'gcc -c main.c 2>/dev/null || true' \
  './main.c 2>/dev/null || true' \
  '/bin/rm main.c 2>/dev/null; true' \
  '{ echo x >g; } & true' \
  'cat /etc/hostname 2>/dev/null; true' \
  'ls / >/dev/null'; do
  assert_match "$(dry -c "$script")" '*"status":"unknown"*' "unknown: $script"
done

assert_match "$(dry --timeout 2 -c 'while :; do :; done')" '*"status":"unknown","reasons":\["time limit"\]*' "an endless loop is stopped"

assert_match "$(printf '%s\n' '{"input":{"command":"echo z >z"}}' | dry)" '*"content":"z\\n"*' "tool calls on stdin"

# calls: file tools where they exist, the script itself when unknown
out=$(dry -f calls -c 'sed -i s/foo/bar/ main.c; echo hi >sub/new; rm sub/old' -c 'gcc -c main.c' -c 'echo 1 >f')
assert_match "$out" '*\{"name":"Edit","input":\{"file_path":"*/main.c","old_string":*' "calls: a change is an Edit"
assert_match "$out" '*\{"name":"Write","input":\{"file_path":"*/sub/new","content":"hi\\n"\}\}*' "calls: a new file is a Write"
assert_match "$out" '*\{"name":"Bash","input":\{"command":"rm -- *sub/old*' "calls: a removal is a Bash rm"
assert_match "$out" '*"command":"gcc -c main.c"\}\}*"command":"echo 1 >f"\}\}' "calls: unknown and later calls stay as they are"

out=$(dry -f stat -c 'echo more >>main.c')
assert_match "$out" '*call 1: ok*M main.c +1' "stat"

# diff: git apply on a copy gives what running the script gives
if command -v git >/dev/null 2>&1; then
  script='sed -i s/foo/bar/ main.c; printf "no newline" >"a b"; : >empty; rm sub/old; ln -s main.c link; mkdir n; seq 30 >n/s'
  second='sed -i -e 2d -e s/^29$/x/ n/s; mv "a b" c'
  cp -R "$d" "$d.run"
  cp -R "$d" "$d.patched"
  (cd "$d.run" && eval "$script" && eval "$second")
  dry -f diff -c "$script" -c "$second" >"$d.diff"
  assert_equal "$?" 0 "diff: nothing left out"
  (cd "$d.patched" && GIT_CEILING_DIRECTORIES=${d%/*} git apply "$d.diff")
  assert_equal "$(diff -r "$d.run" "$d.patched" 2>&1)" "" "diff: applies to the same tree"
  rm -rf "$d.run" "$d.patched" "$d.diff"
fi

summary
