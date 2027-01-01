# tools/dryrun.js: changes of a script, found in the WASI build without touching the files
. "$(dirname "$0")/common.sh"

top=$(cd "$(dirname "$0")/.." && pwd)
wasm=${SHISH_WASM:-$top/build/wasm32-unknown-wasi/shish.wasm}

# needs qjsm or node 26.12+ ($NODE), and a WASI build with ENABLE_TRACE and the file builtins
node="${NODE:-node} --experimental-vfs"
runtimes=
command -v qjsm >/dev/null 2>&1 && runtimes=qjsm
$node -e 'require("node:vfs").ComposableProvider || process.exit(1)' >/dev/null 2>&1 &&
  runtimes="$runtimes node"

if test -z "$runtimes" || test ! -f "$wasm" ||
   ! grep -q 'ENABLE_TRACE[^=]*=ON' "$(dirname "$wasm")/CMakeCache.txt" 2>/dev/null; then
  echo "dryrun: skipped, no runtime or no trace-enabled $wasm"
  summary
  exit
fi

for name in $runtimes; do
echo "== $name"
rt=$name
test "$name" = node && rt=$node

d=${TMPDIR:-/tmp}/dryrun.$$
mkdir -p "$d/sub"
trap 'rm -rf "$d"' EXIT
printf 'a\nfoo\nb\nfoo\n' >"$d/main.c"
echo x >"$d/sub/old"
echo k >"$d/sub/keep"

dry() {
  SHISH_WASM=$wasm $rt "$top/tools/dryrun.js" -C "$d" "$@"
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

# --async: one line per event, a change for every file system operation
out=$(dry --async -c 'echo hi >ev; echo out; echo "a b" >>ev; mkdir md; mv ev md/ev; rm md/ev; gcc -c main.c')
assert_match "$out" '\{"event":"start","call":1,"command":*' "async: start is first"
assert_nomatch "$out" '*"argv":\["cd",*' "async: the injected cd is not reported"
assert_match "$out" '*"op":"create","path":"*/ev"*"argv":\["echo","hi"\]*"op":"write","path":"*/ev","offset":0,"content":"hi\\n"*"data":"out\\n"*' "async: create, then write, then later output"
assert_match "$out" '*"op":"write","path":"*/ev","offset":3,"content":"a b\\n"*' "async: an append is only the new bytes"
assert_match "$out" '*"op":"mkdir","path":"*/md"*"op":"rename","from":"*/ev","to":"*/md/ev"*"op":"delete","path":"*/md/ev","type":"file"*' "async: mkdir, rename, delete"
assert_match "$out" '*"event":"unknown","call":1,"reason":"command not available: *"event":"end","call":1,"status":"unknown"*' "async: unknown, then end"

out=$(dry --async -c 'sed -i s/foo/bar/ main.c')
assert_match "$out" '*"op":"edit","path":"*/main.c","edits":\[\{"old_string":*' "async: sed -i is an edit"
assert_nomatch "$out" '*sedtmp*' "async: its temporary file is not reported"

out=$(dry --async -c 'echo new >tmp; mv tmp main.c')
assert_match "$out" '*"op":"delete","path":"*/tmp"*"op":"edit","path":"*/main.c"*"new_string":"new\\n"*' "async: > tmp; mv is an edit"
assert_nomatch "$out" '*"op":"rename"*' "async: and not a rename"

out=$(dry --sync -c 'echo 1 >t; echo 2 >>t; rm t')
assert_match "$out" '*"changes":\[\]*' "sync: only what is left at the end"

# -C a zip: the tree is in the archive, its top folder is the directory
if command -v zip >/dev/null 2>&1; then
  (cd "$d" && mkdir -p ../z.$$/top && cp main.c ../z.$$/top && cd ../z.$$ && zip -qr "$d/t.zip" top)
  rm -rf "${d%/*}/z.$$"
  out=$(SHISH_WASM=$wasm $rt "$top/tools/dryrun.js" -C "$d/t.zip" -c 'cat main.c; sed -i s/foo/bar/ main.c')
  assert_match "$out" '*"status":"ok"*"stdout":"a\\nfoo\\n*"op":"edit","path":"/top/main.c"*' "zip: read and edit"
  assert_match "$(SHISH_WASM=$wasm $rt "$top/tools/dryrun.js" -C "$d/t.zip" -f diff -c 'rm main.c')" '*a/main.c*' "zip: diff is relative to the top folder"
  rm -f "$d/t.zip"
fi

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
done

summary
