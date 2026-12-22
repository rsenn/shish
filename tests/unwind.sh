#!/bin/sh
. "$(dirname "$0")/common.sh"

## break, continue, return and exit must stop everything between the command
## and its target, and nothing beyond it. Expected values are what bash does.

_sh=$(readlink /proc/$$/exe 2>/dev/null)
[ -x "$_sh" ] || _sh=shish

# t STATUS EXPECTED SCRIPT
t() {
  _out=$("$_sh" -c "$3" 2>/dev/null)
  _st=$?
  assert_equal "$2" "$_out" "output of: $3"
  assert_equal "$1" "$_st" "status of: $3"
}

t 0 '1' 'for i in 1 2 3; do echo $i; break; echo no; done'
t 0 '1
3' 'for i in 1 2 3; do [ $i = 2 ] && continue; echo $i; done'
t 0 'a
b' 'while :; do echo a; break; done; echo b'
t 0 '11
end' 'for i in 1 2; do for j in 1 2; do echo $i$j; break 2; done; done; echo end'
t 0 '11
21' 'for i in 1 2; do for j in 1 2; do echo $i$j; continue 2; done; done'
t 0 'end' 'for i in 1 2; do for j in 1; do break 5; done; echo no; done; echo end'
t 0 'in-f
1
in-f
2' 'f() { break; echo in-f; }; for i in 1 2; do f; echo $i; done'
t 0 'sub
1
sub
2' 'for i in 1 2; do ( break; echo sub ); echo $i; done'
t 0 'end' 'for i in 1 2; do eval break; echo no; done; echo end'
t 0 'end' 'T=/tmp/unw.$$; echo break >$T; for i in 1 2; do . $T; echo no; done; echo end; rm -f $T'
t 0 '1
2' 'T=/tmp/unw.$$; echo continue >$T; for i in 1 2; do echo $i; . $T; echo no; done; rm -f $T'
t 0 '2' 'for i in 1 2; do case $i in 1) continue;; esac; echo $i; done'
t 0 '3' 'i=0; while [ $i -lt 5 ]; do i=$((i+1)); if [ $i = 3 ]; then break; fi; done; echo $i'
t 0 '1' 'for i in 1 2 3; do { echo $i; break; }; done'
t 0 'end' 'while break; do echo no; done; echo end'
t 0 '2' 'i=0; until [ $i = 2 ]; do i=$((i+1)); continue; done; echo $i'
t 0 'end' 'for i in 1 2; do true && break; echo no; done; echo end'
t 0 'end' 'for i in 1 2; do ! break; echo no; done; echo end'
t 0 'end' 'for i in 1 2; do time break 2>/dev/null; echo no; done; echo end'
t 0 '3' 'f() { return 3; echo no; }; f; echo $?'
t 0 '4' 'f() { for i in 1 2; do return 4; done; echo no; }; f; echo $?'
t 0 'no-f
0' 'f() { g; echo no-f; }; g() { return 2; }; f; echo $?'
t 0 '5' 'f() { ( return 5 ); echo $?; }; f'
t 0 '6' 'f() { x=$(return 6); echo $?; }; f'
t 0 '7' 'f() { eval '\''return 7'\''; echo no; }; f; echo $?'
t 0 '8' 'f() { if return 8; then echo no; fi; echo no; }; f; echo $?'
t 0 '3' 'T=/tmp/unw.$$; echo '\''return 3; echo no'\'' >$T; . $T; echo $?; rm -f $T'
t 0 '3' '(exit 3); echo $?'
t 0 '6' 'f() { exit 6; echo no; }; (f; echo no2); echo $?'
t 0 'y' 'echo $(exit 2; echo no) y'
t 0 '[] 7' 'x=$(f() { exit 7; }; f; echo no); echo "[$x]" $?'
t 4 'a' 'echo a; exit 4; echo no'
t 0 'mid
bye' 'trap '\''echo bye'\'' EXIT; (exit 1); echo mid'
t 0 'sub
after' '(trap '\''echo sub'\'' EXIT; exit 1); echo after'
t 3 '' 'eval '\''exit 3'\''; echo no'
t 0 '2' 'for i in 1 2; do (exit 2); done; echo $?'
t 1 '' 'set -e; f() { false; echo no; }; f; echo no2'
t 1 '' 'set -e; ( false; echo no ); echo no2'
t 0 'yes' 'set -e; false && true; echo yes'
t 0 'yes' 'set -e; if false; then :; fi; echo yes'
t 1 '' 'set -e; for i in 1 2; do false; echo no; done; echo no2'
t 1 '' 'set -e; x=$(false; echo no); echo no2'
t 0 '5' '{ exit 5; } & wait $!; echo $?'
t 0 'after' '(echo ${x?boom}; echo no); echo after'
t 0 '[]' 'x=$(: ${y?boom}; echo no); echo "[$x]"'
t 0 'after' '(: $((1/0)); echo no); echo after'
t 5 't' 'trap '\''echo t; exit 5'\'' EXIT; exit 1'
t 0 'end' 'trap '\''break'\'' USR1; for i in 1 2; do kill -USR1 $$; echo no; done; echo end'
t 0 '3' 'f() { trap '\''return 3'\'' USR1; kill -USR1 $$; echo no; }; f; echo $?'
t 1 '' ': ${x?boom}; echo no'
t 1 '' 'set -u; echo $nope; echo no'
t 1 '' 'echo $((1/0)); echo no'
t 1 '' 'readonly r=1; r=2; echo no'
t 1 '' 'for i in 1; do echo ${x?boom}; echo no; done; echo no2'
t 1 '' 'case ${x?boom} in *) echo no;; esac; echo no2'
t 1 '' 'for i in ${x?boom}; do echo no; done; echo no2'
t 1 '' 'echo hi >${x?boom}; echo no'
t 1 '' 'x=${x?boom}; echo no'
t 0 '0' 'while :; do false; break; done; echo $?'
t 0 '0' 'for i in 1 2; do false; continue; done; echo $?'
t 0 't
2' '(trap "echo t" EXIT; return 2); echo $?'
t 0 'ok' 'set -e; for i in 1 2; do false || break; done; echo ok'
t 0 '1
2' 'for i in 1 2; do break | cat; echo $i; done'
t 0 '3' 'f() { for i in 1 2; do { return 3; } >/dev/null; echo no; done; }; f; echo $?'
t 0 '2' 'a=1; for i in 1; do a=2 break; done; echo $a'
t 0 '3' 'f() { time return 3 2>/dev/null; echo no; }; f; echo $?'
t 0 '3' 'f() { command return 3; echo no; }; f; echo $?'
t 0 '3' '(exit 3; echo no); echo $?'
t 0 '4' '(for i in 1 2; do exit 4; done; echo no); echo $?'
t 0 '5' '(f() { exit 5; }; f; echo no); echo $?'
t 0 '1' '(set -e; false; echo no); echo $?'
t 0 '1' '(set -e; true; false
echo no); echo $?'
t 0 'ran' '(echo ${x?boom} $(echo no >&2); echo no) 2>/dev/null; echo ran'
t 0 'after' '(x=${y?} z=1; echo no) 2>/dev/null; echo after'
t 0 'after' '(a=1 b=${y?}; echo no) 2>/dev/null; echo after'
t 0 '[]' '(echo ${z:=${y?}}; echo no) 2>/dev/null; echo "[$z]"'
t 0 'after' '(for i in a ${y?}; do echo no; done; echo no) 2>/dev/null; echo after'
t 0 'after' '(case a in ${y?}) echo no;; *) echo no;; esac; echo no) 2>/dev/null; echo after'
t 0 'after' 'rm -f /tmp/unw.$$; (echo hi >/tmp/unw.$$${y?}; echo no) 2>/dev/null; ls /tmp/unw.$$ 2>/dev/null; echo after'
t 0 '[]' '(echo $((1/0)) $((x=5)); echo no) 2>/dev/null; echo "[$x]"'
t 0 'yes
0' '(exit 2 | cat; echo yes); echo $?'
t 0 't
7' '(trap '\''echo t; exit 7'\'' EXIT; exit 1; echo no); echo $?'
t 0 't
1' '(trap '\''echo t'\'' EXIT; set -e; false; echo no); echo $?'
t 0 't
7' '(trap '\''echo t; exit 7'\'' EXIT); echo $?'
t 0 '6' '(trap '\''exit 8'\'' USR1; (:); sh_pid=$$; eval '\''exit 6'\''; echo no); echo $?'
t 0 '3' '(! exit 3; echo no); echo $?'
t 0 '3' '(exit 3 && echo no || echo no); echo $?'
t 0 '3' '(if exit 3; then echo no; fi; echo no); echo $?'
t 0 '3' '(while exit 3; do echo no; done; echo no); echo $?'
t 0 '3' '(time exit 3 2>/dev/null; echo no); echo $?'
t 0 '3' '(command exit 3; echo no); echo $?'
t 0 '9[]' 'x=$(f() { eval '\''exit 9'\''; echo no; }; f; echo no); echo "$?[$x]"'
t 0 '9' 'T=/tmp/unw.$$; echo '\''exit 9'\'' >$T; (. $T; echo no); echo $?; rm -f $T'
t 9 'bye' 'T=/tmp/unw.$$; echo '\''exit 9'\'' >$T; f() { . $T; echo no; }; trap '\''rm -f $T; echo bye'\'' EXIT; f; echo no'
t 0 'a
b' 'T=/tmp/unw.$$; printf '\''echo a'\'' >$T; . $T; echo b; rm -f $T'
t 0 'foo bar
0' '(exec echo foo bar); echo $?'
t 0 '0' 'x=$(exec true; echo no); echo $?$x'

summary
