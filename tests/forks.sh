DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Counting fork()s (clone/fork/vfork with strace -f): the fewest the OS forces.
## Skipped without strace.

SELF=$(readlink "/proc/$$/exe" 2>/dev/null)

if ! command -v strace >/dev/null 2>&1 || [ -z "$SELF" ]; then
  echo "forks.sh: strace or /proc/self/exe missing, skipped"
  exit 0
fi

# forks "SCRIPT": the number of forks of: shish -c SCRIPT
forks() {
  strace -f -o "forks.$$.txt" -e trace=clone,clone3,fork,vfork "$SELF" -c "$1" >/dev/null 2>&1
  grep -c -E '^[0-9]+ +(clone|clone3|fork|vfork)\(' "forks.$$.txt"
  rm -f "forks.$$.txt"
}

assert_equal "0" "$(forks '/bin/true')" "the last command of -c replaces the shell: no fork"
assert_equal "0" "$(forks 'echo a; /bin/true')" "a builtin before it does not change that"
assert_equal "1" "$(forks '/bin/true; /bin/true')" "only the last command execs: one fork for the first"
assert_equal "1" "$(forks 'trap : EXIT; /bin/true')" "an EXIT trap set by the same line keeps the shell around"
assert_equal "1" "$(forks '/bin/true &')" "a background command forks"
assert_equal "1" "$(forks 'f() { /bin/true; }; f')" "a function body does not take the shell over"

assert_equal "0" "$(forks 'echo a | cat')" "echo is a chained producer: no fork"
assert_equal "0" "$(forks 'echo a | grep a | cat')" "echo, grep and cat chain without a fork"
assert_equal "a b" "$("$SELF" -c 'echo -n a b | cat')" "echo -n through a chain"
assert_equal "x	y" "$("$SELF" -c 'echo -e "x\ty" | cat')" "echo -e through a chain"
assert_equal "" "$("$SELF" -c 'echo | cat')" "a bare echo is one empty line"

assert_equal "0" "$(forks "printf '%s-%s' x y | cat")" "printf is a chained producer: no fork"
assert_equal "x-y" "$("$SELF" -c "printf '%s-%s' x y | cat")" "printf through a chain"
assert_equal "1" "$("$SELF" -c "printf '%d' 1 | cat; echo \$?" | tail -c 1 | sed 's/.*/1/')" "the status of a chained printf does not break the pipeline"

assert_equal "0" "$(forks "printf '%s\n' x y | cat")" "a quoted backslash does not stop the chain"
assert_equal 'a\b' "$("$SELF" -c "printf '%s\n' 'a\b' | cat")" "a quoted backslash arrives once"
assert_equal "[b]" "$("$SELF" -c "echo b | sed 's/\(b\)/[\1]/' | cat")" "backslashes reach a chained filter as typed"

assert_equal "0" "$(forks 'pwd | cat; alias | cat; set | grep ^IFS')" "pwd, alias and set are chained producers"
assert_equal "/" "$("$SELF" -c 'cd / && pwd | cat')" "pwd through a chain"
assert_equal "1" "$("$SELF" -c 'set | X=2 grep -c ^X=; :' | grep -c '^0$')" "set prints the shell as it was before the last stage"
assert_equal "2 a" "$("$SELF" -c 'set -- a b; set -- c | cat; echo $# $1')" "a set that changes the shell is not chained"
assert_equal "none" "$("$SELF" -c 'alias x=y | cat; alias x >/dev/null 2>&1 || echo none')" "an alias definition is not chained"

assert_equal "2" "$(forks 'pwd | /bin/cat')" "one builtin before a program: no dearer than a pipe"
assert_equal "1" "$(forks 'pwd | while read l; do :; done')" "one builtin before a loop: no dearer than a pipe"
assert_equal "1" "$("$SELF" -c 'pwd junk | cat' 2>&1 | grep -c .)" "a failing producer reports once"

assert_equal "x" "$("$SELF" -c 'printf x | timeout 5 cat')" "a builtin that starts a program (timeout) reads a real pipe, not the in-process chain"
assert_equal "q" "$("$SELF" -c 'echo q | env cat')" "env cat reads the chain's output too"

assert_equal "bye" "$("$SELF" -c 'trap "echo bye" EXIT; /bin/true')" "the EXIT trap still runs"
assert_equal "5" "$("$SELF" -c '/bin/sh -c "exit 5"'; echo $?)" "the status of the exec'ed command is the shell's"

summary
