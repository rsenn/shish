# tools/dryrun.js on a zip built here: every option, format and error, and each format replayed
# on an extracted copy gives what a real shell does there. needs zip, unzip; python3 for URLs
. "$(dirname "$0")/common.sh"

top=$(cd "$(dirname "$0")/.." && pwd)
wasm=${SHISH_WASM:-$top/build/wasm32-unknown-wasi/shish.wasm}
apply=$top/tests/dryrun-apply.js

node="${NODE:-node} --experimental-vfs"
runtimes=
command -v qjsm >/dev/null 2>&1 && runtimes=qjsm
$node -e 'require("node:vfs").ComposableProvider || process.exit(1)' >/dev/null 2>&1 &&
  runtimes="$runtimes node"

if test -z "$runtimes" || test ! -f "$wasm" || ! command -v zip >/dev/null 2>&1 ||
   ! command -v unzip >/dev/null 2>&1 ||
   ! grep -q 'ENABLE_TRACE[^=]*=ON' "$(dirname "$wasm")/CMakeCache.txt" 2>/dev/null; then
  echo "dryrun-zip: skipped, no runtime, no zip/unzip or no trace-enabled $wasm"
  summary
  exit
fi

d=${TMPDIR:-/tmp}/dryrun-zip.$$
server=
trap 'test -z "$server" || kill "$server" 2>/dev/null; rm -rf "$d"' EXIT
mkdir -p "$d/src/top/sub dir/deep" "$d/src/top/emptydir" "$d/tmp"

# --- the archive ---------------------------------------------------------------
(
  cd "$d/src/top" || exit 1
  printf 'a\nfoo\nb\nfoo\n' >main.c
  : >empty
  printf 'x\000\001\377y' >bin
  printf 'no newline' >nonl
  printf 'a\r\nb\r\n' >crlf
  echo deep >'sub dir/deep/f g.txt'
  echo keep >'sub dir/keep'
  echo q >"it's"
  echo dash >./-dash
  echo hid >.hidden
  printf '#!/bin/sh\necho run\n' >run.sh
  chmod +x run.sh
  ln -s main.c link
  seq 20000 >big
  i=0
  while test $i -lt 40; do echo "member $i" >"sub dir/m$i"; i=$((i + 1)); done
)
(cd "$d/src" && zip -qry "$d/deflated.zip" top && zip -qry0 "$d/stored.zip" top &&
  zip -qryD "$d/nodirs.zip" top && cp "$d/deflated.zip" "$d/UPPER.ZIP" &&
  printf 'a comment\n' | zip -qz "$d/UPPER.ZIP" >/dev/null)
sum=$(cksum <"$d/deflated.zip")

# a tree as text: type, name, link target or content checksum
manifest() {
  (cd "$1" && find . | LC_ALL=C sort | while IFS= read -r p; do
    if test -L "$p"; then printf 'l %s -> %s\n' "$p" "$(readlink "$p")"
    elif test -d "$p"; then printf 'd %s\n' "$p"
    else printf 'f %s %s\n' "$p" "$(cksum <"$p")"; fi
  done)
}

# dry ARGS: dryrun.js on the deflated archive
dry() {
  run -C "$d/deflated.zip" "$@"
}
run() {
  SHISH_WASM=$wasm TMPDIR="$d/tmp" $rt "$top/tools/dryrun.js" "$@" 2>"$d/stderr"
}

# known ID DESCRIPTION OUTPUT PATTERN: a bug listed in BUGS; reported, never a failure
known() {
  case "$3" in
  $4) report "$2 ($1 is fixed: make this an assert_match)" 0 ;;
  *) echo "$2: KNOWN BUG $1" >&2 ;;
  esac
}

# fails DESCRIPTION PATTERN ARGS: a non-zero exit and a message
fails() {
  what=$1 pat=$2
  shift 2
  out=$(run "$@")
  st=$?
  assert_nomatch "$st" 0 "$what: exit status"
  assert_match "$out$(cat "$d/stderr")" "$pat" "$what: message"
}

# early DESCRIPTION PATTERN ARGS: fails(), for errors thrown before dryrun.js's first await
early() {
  if test "$name" = node; then
    fails "$@"
  else
    what=$1
    shift 2
    run "$@" >/dev/null
    known dryrun-errors-silent-qjsm "$rt: $what: exit status" "$?" '[1-9]*'
  fi
}

# same DESCRIPTION SCRIPT...: dryrun.js's formats, replayed, against a real shell
same() {
  what=$1
  shift
  rm -rf "$d/real"
  mkdir "$d/real"
  (cd "$d/real" && unzip -q "$d/deflated.zip")
  n=$#
  for s; do
    (cd "$d/real/top" && sh -c "$s") >>"$d/real.out" 2>/dev/null
    set -- "$@" -c "$s"
  done
  shift "$n"
  want=$(manifest "$d/real/top")

  for f in json calls async diff; do
    rm -rf "$d/got"
    mkdir "$d/got"
    (cd "$d/got" && unzip -q "$d/deflated.zip")
    case $f in
    async) dry --async "$@" >"$d/out" ;;
    *) dry -f $f "$@" >"$d/out" ;;
    esac
    st=$?
    if test $f = diff; then
      # a patch cannot say binary files or empty directories: it then exits 1
      test $st = 0 || continue
      test ! -s "$d/out" || (cd "$d/got/top" && GIT_CEILING_DIRECTORIES=$d git apply "$d/out")
    else
      $rt "$apply" $f "$d/got/top" /top "$d/out" >"$d/apply.log" 2>&1 || cat "$d/apply.log" >&2
    fi
    got=$(manifest "$d/got/top")
    # git apply removes the directories it empties, and cannot make empty ones
    if test $f = diff; then
      got=$(printf '%s\n' "$got" | grep -v '^d ')
      assert_equal "$got" "$(printf '%s\n' "$want" | grep -v '^d ')" "$rt $f: $what"
    else
      assert_equal "$got" "$want" "$rt $f: $what"
    fi
  done
  rm -f "$d/real.out"
}

# out DESCRIPTION SCRIPT: stdout and exit status as a real shell gives them
out() {
  rm -rf "$d/real"
  mkdir "$d/real"
  (cd "$d/real" && unzip -q "$d/deflated.zip")
  want=$(cd "$d/real/top" && LC_ALL=C sh -c "$2" 2>/dev/null)
  st=$?
  got=$(dry -c "$2")
  # the JSON string of $want plus its newline
  json=$(printf '%s' "$want" | sed 's/\\/\\\\/g; s/"/\\"/g; s/\t/\\t/g; s/\r/\\r/g' | awk '{ printf "%s\\n", $0 }')
  case $got in
  *"\"status\":\"ok\",\"reasons\":[],\"exit\":$st,\"stdout\":\"$json\""*) report "$rt: $1" 0 ;;
  *) report "$rt: $1: want exit $st '$json', got $got" 1 ;;
  esac
}

for name in $runtimes; do
  echo "== $name" >&2
  rt=$name
  test "$name" = node && rt=$node

  # --- reading ---------------------------------------------------------------
  out "list every directory" 'LC_ALL=C ls -A . "sub dir/deep" emptydir'
  out "sizes" 'cat main.c empty nonl | wc -c; wc -c <big; wc -c <bin; wc -c <crlf'
  out "large member" 'tail -n 3 big; head -n 2 big; grep -c 7 big'
  out "many members" 'cat "sub dir"/m*'
  out "odd names" 'cat "it'\''s" ./-dash .hidden "sub dir/deep/f g.txt"'
  out "CRLF and no final newline" 'cat crlf nonl; echo'
  out "test types" 'test -f main.c && echo f; test -d emptydir && echo d; test -x run.sh && echo x; test -e nothing || echo n'
  out "empty file" 'test -f empty && test ! -s empty && echo empty'
  out "missing file" 'cat nothing'
  out "file as a directory" 'cat main.c/x'
  out "exit status" 'echo out; exit 7'
  out "substitution, pipe, here-doc" 'x=$(cat main.c); echo "$x" | grep -c foo; cat <<E
$(head -n 1 main.c)
E'
  assert_match "$(dry -c 'cat main.c; ls; find .')" '*"changes":\[\]}' "$rt: reading changes nothing"
  assert_match "$(dry -c 'cat nothing')" '*"stderr":"*nothing: No such file*' "$rt: stderr is returned"
  assert_match "$(dry -c pwd)" '*"stdout":"/top\\n"*' "$rt: starts in the top folder"

  out_link=$(dry -c 'readlink link; cat link; test -L link && echo L')
  if test "$name" = qjsm; then
    assert_match "$out_link" '*"stdout":"main.c\\na\\nfoo\\nb\\nfoo\\nL\\n"*' "$rt: a symlink in the zip"
  else
    known dryrun-zip-symlink-node "$rt: a symlink in the zip" "$out_link" '*"stdout":"main.c\\na\\nfoo\\nb\\nfoo\\nL\\n"*'
  fi

  # --- changes, replayed -------------------------------------------------------
  same "nothing" 'cat main.c'
  same "new file" 'echo hello >new'
  same "overwrite" 'echo hello >main.c'
  same "append" 'echo more >>main.c'
  same "append without a newline" 'printf tail >>nonl; echo >>nonl'
  same "truncate" ': >main.c'
  same "fill an empty file" 'echo x >empty'
  same "empty new file" ': >new; touch new2'
  same "edit the middle of a large file" 'sed -i "s/^10000\$/changed/" big'
  same "edit repeated lines" 'sed -i s/foo/bar/ main.c'
  same "delete lines" 'sed -i -e 1d -e 3d main.c'
  same "CRLF edit" 'sed -i s/b/c/ crlf'
  same "binary files" 'printf "\000\377\200" >nb; printf "\002" >>bin; cp bin bin2'
  same "remove files" 'rm main.c .hidden ./-dash "it'\''s"'
  same "remove a tree" 'rm -r "sub dir"'
  same "remove an empty directory" 'rmdir emptydir'
  same "make directories" 'mkdir n; mkdir -p a/b/c; echo 1 >a/b/c/f; mkdir emptydir/in "sub dir/deep/in"'
  same "rename a file" 'mv main.c moved'
  same "rename over a file" 'mv nonl main.c'
  same "rename a tree" 'mv "sub dir" sd'
  same "copy a tree" 'cp -R "sub dir" copy'
  same "temporary file, then mv" 'sed s/foo/baz/ main.c >tmp && mv tmp main.c'
  same "file to directory" 'rm main.c; mkdir main.c; echo in >main.c/f'
  same "directory to file" 'rmdir emptydir; echo now >emptydir'
  same "new symlinks" 'ln -s main.c l2; ln -s nowhere dangling; ln -s "sub dir" dl'
  same "made and removed" 'echo 1 >t; echo 2 >>t; rm t; mkdir u; rmdir u'
  same "write in a subdirectory" 'cd "sub dir/deep"; echo 1 >r; cd ..; echo 2 >>keep'
  same "several calls" 'echo 1 >f' 'echo 2 >>f; mkdir n' 'mv f n/f' 'sed -i s/1/one/ n/f' 'rm main.c' 'echo again >main.c'
  if test "$name" = qjsm; then
    same "write through a symlink" 'echo z >>link'
    same "remove a symlink, not its target" 'rm link'
    known dryrun-resymlink-qjsm "$rt: retarget a symlink" "$(dry -c 'rm link; ln -s nonl link')" '*"op":"symlink"*'
  else
    # node takes the zip's link for a file: git apply refuses its patch
    known dryrun-zip-symlink-node "$rt: remove a symlink" "$(dry -c 'rm link')" '*"type":"symlink"*'
    known dryrun-zip-symlink-node "$rt: write through a symlink" "$(dry -c 'echo z >>link')" '*"path":"/top/main.c"*'
  fi

  assert_match "$(dry -c 'echo 1 >/tmp/x; cat /tmp/x; echo n >/dev/null')" '*"status":"ok"*"stdout":"1\\n"*' "$rt: /tmp and /dev/null work"

  # --- what cannot run ---------------------------------------------------------
  for script in 'gcc -c main.c' './run.sh' './main.c' '/bin/rm main.c' 'sh run.sh' 'echo & true' \
    'cat /etc/hostname' 'ls /' 'echo x >/etc/x' 'cd ..; ls'; do
    assert_match "$(dry -c "$script; true")" '*"status":"unknown","reasons":\["*' "$rt: unknown: $script"
  done
  assert_match "$(dry --timeout 1 -c 'echo 1 >f; while :; do :; done')" '*"reasons":\["time limit"\]*/top/f*' "$rt: time limit keeps the changes made"
  r=$(dry -c 'echo 1 >a' -c 'gcc x' -c 'echo 2 >b')
  assert_match "$r" '\{"call":1,"status":"ok"*"call":2,"status":"unknown"*"call":3,"status":"ok"*"after_unknown":true}' "$rt: calls after an unknown one are marked"
  assert_nomatch "$(printf '%s\n' "$r" | sed -n 1,2p)" '*after_unknown*' "$rt: earlier calls are not"

  # --- formats -------------------------------------------------------------------
  assert_equal "$(dry -c 'echo 1 >f')" "$(dry --sync --format json -c 'echo 1 >f')" "$rt: json and --sync are the default"
  r=$(dry -f calls -c 'echo 1 >f' -c 'gcc x' -c 'echo 2 >g')
  assert_match "$r" '\{"name":"Write"*"name":"Bash","input":\{"command":"gcc x"\}\}*"name":"Bash","input":\{"command":"echo 2 >g"\}\}' "$rt: calls keeps scripts from the unknown one on"
  r=$(dry -f stat -c 'sed -i s/foo/bar/ main.c; echo 1 >new; rm nonl; mkdir n; printf "\000" >z')
  assert_match "$r" 'call 1: ok*D nonl -1*' "$rt: stat: removed"
  assert_match "$r" '*M main.c +2 -2*' "$rt: stat: modified"
  assert_match "$r" '*A n/*' "$rt: stat: directory"
  assert_match "$r" '*A new +1*' "$rt: stat: added"
  assert_match "$r" '*A z (binary)*' "$rt: stat: binary"
  assert_match "$(dry -f stat -c 'gcc x')" 'call 1: unknown: command not available: "gcc"*' "$rt: stat: the reason"

  r=$(dry -f diff -c 'printf "\000" >z; mkdir n; echo 1 >/tmp/o; echo 1 >ok')
  assert_equal "$?" 1 "$rt: diff: incomplete is exit status 1"
  assert_match "$r" '*# binary file: /top/z*' "$rt: diff: names a binary file"
  assert_match "$r" '*# empty directory: /top/n*' "$rt: diff: names an empty directory"
  assert_match "$r" '*# outside the directory: /tmp/o*' "$rt: diff: names a file outside"
  assert_match "$r" '*+++ b/ok*' "$rt: diff: has the rest"
  assert_match "$(dry -f diff -c 'gcc x')" '# call 1: command not available*' "$rt: diff: names an unknown call"
  assert_equal "$(dry -f diff -c 'cat main.c')" "" "$rt: diff: no change, no output"

  r=$(dry --async -c 'echo o; echo e >&2' -c 'exit 5')
  assert_match "$r" '\{"event":"start","call":1,"command":"echo o; echo e >&2"}*' "$rt: async: start"
  assert_match "$r" '*"event":"stdout","call":1,"data":"o\\n"}*"event":"stderr","call":1,"data":"e\\n"}*' "$rt: async: stdout, stderr"
  assert_match "$r" '*"event":"end","call":1,"status":"ok","reasons":\[\],"exit":0}*"event":"start","call":2*"event":"end","call":2*"exit":5}' "$rt: async: end per call"

  # --- options and input -----------------------------------------------------------
  assert_match "$(run -h)" 'usage: dryrun.js*' "$rt: -h"
  assert_match "$(run --help)" 'usage: dryrun.js*' "$rt: --help"
  echo 'echo from file >f' >"$d/script"
  assert_match "$(dry "$d/script")" '*"content":"from file\\n"*' "$rt: a FILE is one call"
  assert_match "$(dry -c 'echo 1 >o' "$d/script" -c 'cat f o')" '*"call":3*"stdout":"from file\\n1\\n"*' "$rt: -c and FILE run in order"
  r=$(printf '%s\n\n%s\n%s\n' '"echo 1 >a"' '{"command":"echo 2 >b"}' '{"input":{"command":"cat a b"}}' | dry)
  assert_match "$r" '*"call":3*"stdout":"1\\n2\\n"*' "$rt: the three stdin forms, blank lines skipped"
  assert_match "$(SHISH_WASM= $rt "$top/tools/dryrun.js" --wasm "$wasm" -C "$d/deflated.zip" -c pwd 2>/dev/null)" '*"/top\\n"*' "$rt: --wasm"
  assert_match "$(cd "$d" && run -C deflated.zip -c pwd)" '*"/top\\n"*' "$rt: -C with a relative path"

  for z in stored nodirs; do
    r=$(run -C "$d/$z.zip" -c 'cat main.c "sub dir/deep/f g.txt"; wc -l <big')
    assert_match "$r" '*"stdout":"a\\nfoo\\nb\\nfoo\\ndeep\\n20000\\n"*' "$rt: $z archive"
  done
  assert_match "$(run -C "$d/UPPER.ZIP" -c 'head -n 1 main.c')" '*"stdout":"a\\n"*' "$rt: .ZIP with an archive comment"

  # --- errors ------------------------------------------------------------------------
  early "unknown format" '*unknown format: xml*' -C "$d/deflated.zip" -f xml -c :
  early "--async with -f" '*-f goes with --sync*' -C "$d/deflated.zip" --async -f diff -c :
  early "stdin without a command" '*no command in*' -C "$d/deflated.zip" <<E
{"nothing":1}
E
  fails "no such zip" '*' -C "$d/no.zip" -c :
  echo garbage >"$d/garbage.zip"
  fails "not a zip" '*' -C "$d/garbage.zip" -c :
  head -c 100 "$d/deflated.zip" >"$d/short.zip"
  fails "truncated zip" '*' -C "$d/short.zip" -c :
  printf 'PK\005\006\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000' >"$d/none.zip"
  fails "empty zip" '*not a single top folder*' -C "$d/none.zip" -c :
  (cd "$d/src/top" && rm -f "$d/flat.zip" && zip -q "$d/flat.zip" main.c)
  fails "one file, no folder" '*not a single top folder*' -C "$d/flat.zip" -c :
  (cd "$d/src/top" && rm -f "$d/two.zip" && zip -qr "$d/two.zip" emptydir "sub dir")
  fails "two top folders" '*not a single top folder*' -C "$d/two.zip" -c :
  fails "no such wasm" '*' --wasm "$d/no.wasm" -C "$d/deflated.zip" -c :

  # --- a non-ASCII name ------------------------------------------------------------------
  mkdir -p "$d/u/top"
  echo u >"$d/u/top/ü.txt"
  echo a >"$d/u/top/a"
  (cd "$d/u" && rm -f "$d/u.zip" && zip -qr "$d/u.zip" top)
  r=$(run -C "$d/u.zip" -c 'cat a ü.txt')
  if test "$name" = node; then
    assert_match "$r" '*"stdout":"a\\nu\\n"*' "$rt: a non-ASCII name"
  else
    known dryrun-zip-utf8-qjsm "$rt: a non-ASCII name" "$r" '*"stdout":"a\\nu\\n"*'
  fi

  # --- a URL ---------------------------------------------------------------------------------
  if command -v python3 >/dev/null 2>&1; then
    python3 -I -u -m http.server 0 --bind 127.0.0.1 --directory "$d" >"$d/http.log" 2>&1 &
    server=$!
    port=
    i=0
    while test -z "$port" && test $i -lt 50; do
      sleep 0.1
      port=$(sed -n 's/.*port \([0-9]*\).*/\1/p' "$d/http.log")
      i=$((i + 1))
    done
    url=http://127.0.0.1:$port
    assert_match "$(run -C "$url/deflated.zip" -c 'head -n 1 main.c')" '*"stdout":"a\\n"*' "$rt: a URL"
    assert_match "$(run -C "$url/deflated.zip?x=1" -c 'pwd')" '*"/top\\n"*' "$rt: a URL with a query"
    assert_equal "$(ls "$d/tmp")" "" "$rt: no downloaded file is left"
    fails "HTTP 404" '*HTTP 404*' -C "$url/no.zip" -c :
    fails "URL of a bad zip" '*' -C "$url/garbage.zip" -c :
    known dryrun-zip-url-tempfile "$rt: a bad download is removed" "$(ls "$d/tmp")" ''
    rm -f "$d"/tmp/*
    kill "$server"
    server=
  fi

  assert_equal "$(cksum <"$d/deflated.zip")" "$sum" "$rt: the archive is not written"
done

summary
