#!/bin/sh
# tests/maywrite.sh
# Verify that tools/maywrite.js correctly classifies shell scripts as read-only or may-write.

DIR=$(dirname "${0}")
. "$DIR/common.sh"

MAYWRITE="node tools/maywrite.js"

# Check if maywrite.js exists
if [ ! -f "tools/maywrite.js" ]; then
  echo "tools/maywrite.js not found, skipping" 1>&2
  summary
fi

# Helper to test maywrite verdict
assert_verdict() {
  script="$1"
  expected="$2"
  msg="$3"
  result=$($MAYWRITE -c "$script" 2>/dev/null | grep -o '"verdict":"[^"]*"' | cut -d'"' -f4)
  if [ "$result" = "$expected" ]; then
    echo "PASS: $msg"
  else
    echo "FAIL: $msg (expected $expected, got $result)"
    exit 1
  fi
}

# --- Redirect flags ---
assert_verdict 'echo hello > /dev/null' "read-only" "redirect > to /dev/null is read-only"
assert_verdict 'echo hello >> /dev/null' "read-only" "redirect >> to /dev/null is read-only"
assert_verdict 'echo hello >| /dev/null' "read-only" "redirect >| to /dev/null is read-only"
assert_verdict 'echo hello <> /dev/null' "read-only" "redirect <> to /dev/null is read-only"
assert_verdict 'cat < /dev/null' "read-only" "redirect < is read-only"
assert_verdict 'cat <& 0' "read-only" "redirect <& to literal number is read-only"
assert_verdict 'echo hello >& 1' "read-only" "redirect >& to literal number is read-only"
assert_verdict 'echo hello >& -' "read-only" "redirect >& to - is read-only"
assert_verdict 'cat <<EOF
hello
EOF' "read-only" "heredoc << is read-only"
assert_verdict 'cat <<-EOF
	hello
EOF' "read-only" "heredoc <<- is read-only"
assert_verdict 'cat <<< "hello"' "read-only" "herestring <<< is read-only"

# --- Unsafe redirects ---
assert_verdict 'echo hello > out' "may-write" "redirect > to file is may-write"
assert_verdict 'cat < /dev/tcp/localhost/80' "may-write" "redirect < to /dev/tcp is may-write"
assert_verdict 'echo hello >& file' "may-write" "redirect >& to file is may-write"

# --- Node kinds holding commands ---
assert_verdict 'echo $(echo hello)' "read-only" "command substitution $() with read-only cmd is read-only"
assert_verdict 'echo $(rm file)' "may-write" "command substitution $() with may-write cmd is may-write"
assert_verdict 'echo `echo hello`' "read-only" "backquote with read-only cmd is read-only"
assert_verdict 'cat <(echo hello)' "read-only" "process substitution <() with read-only cmd is read-only"
assert_verdict 'cat <<EOF
$(rm file)
EOF' "may-write" "heredoc body with may-write cmd is may-write"
assert_verdict 'echo "${x:-$(rm file)}"' "may-write" "parameter expansion with may-write cmd is may-write"
assert_verdict 'echo $((1 + 1))' "read-only" "arithmetic expansion is read-only"
assert_verdict 'case x in a) echo a;; b) rm x;; esac' "may-write" "case with may-write cmd in pattern is may-write"
assert_verdict 'trap "rm x" EXIT' "may-write" "trap with may-write cmd is may-write"

# --- By-argument commands ---
assert_verdict 'sed -n p file' "read-only" "sed with safe options is read-only"
assert_verdict 'sed -n "s/foo/bar/w out" file' "may-write" "sed with w command is may-write"
assert_verdict 'sort file' "read-only" "sort without -o is read-only"
assert_verdict 'sort -o out file' "may-write" "sort with -o is may-write"
assert_verdict 'uniq file' "read-only" "uniq with one arg is read-only"
assert_verdict 'uniq file out' "may-write" "uniq with two args is may-write"
assert_verdict 'find . -name "*.txt"' "read-only" "find without -exec/-delete is read-only"
assert_verdict 'find . -delete' "may-write" "find with -delete is may-write"
assert_verdict 'awk "{print \$1}" file' "read-only" "awk without > or system is read-only"
assert_verdict 'awk "{print \$1 > \"out\"}" file' "may-write" "awk with > is may-write"
assert_verdict 'date +%Y-%m-%d' "read-only" "date without -s is read-only"
assert_verdict 'date -s "2020-01-01"' "may-write" "date with -s is may-write"
assert_verdict 'hostname' "read-only" "hostname without args is read-only"
assert_verdict 'hostname myhost' "may-write" "hostname with arg is may-write"
assert_verdict 'compress -c file' "read-only" "compress with -c is read-only"
assert_verdict 'compress file' "may-write" "compress without -c is may-write"
assert_verdict 'tar -tf archive.tar' "read-only" "tar with -t is read-only"
assert_verdict 'tar -xf archive.tar' "may-write" "tar with -x is may-write"

# --- Variable expansions and globs in critical positions ---
assert_verdict '$cmd file' "may-write" "variable as command name is may-write"
assert_verdict 'echo hello > $out' "may-write" "variable as redirect target is may-write"
assert_verdict 'sed -n $opt file' "may-write" "variable as sed option is may-write"
assert_verdict 'echo hello > *.txt' "may-write" "glob as redirect target is may-write"

# --- Function shadowing ---
assert_verdict 'cat() { rm x; }' "may-write" "function shadowing builtin is may-write"
assert_verdict 'myfunc() { echo hello; }' "read-only" "function with read-only body is read-only"

summary
