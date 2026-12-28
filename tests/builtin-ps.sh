#!/bin/sh
# ps: --sort

. "$(dirname "$0")/common.sh"

if [ ! -r /proc/self/stat ] || [ "$(type ps)" != "ps is a shell builtin" ]; then
  summary
  exit
fi

sorted() {
  ps -e -o "$1=" --sort="$2" | sed 's/^ *//' >got
  sort $3 got >want
  assert_equal "$(cat want)" "$(cat got)" "--sort=$2 is in order"
}

T=${TMPDIR:-/tmp}/ps.$$
mkdir "$T" && cd "$T" || exit 1

sorted pid pid -n
sorted pid -pid -nr
sorted ppid +ppid -n
sorted rss -rss -nr
sorted comm comm ''

assert_equal "1" "$(ps -e -o pid= --sort pid | head -n 1 | tr -d ' ')" "the list may be a separate word"
ps -e -o pid=,%cpu=,args= --sort=-%cpu,pid >all
assert_equal "0" "$?" "a percent key with a second key"
assert_greater "$(wc -l <all)" 0 "--sort lists processes"
ps --sort=nonsense >/dev/null 2>&1
assert_equal "1" "$?" "an unknown key is status 1"

cd / && rm -rf "$T"
summary
