#!/bin/sh
. "$(dirname "$0")/common.sh"

## non-local control flow without longjmp: everything between the command that
## leaves and its target must stop, and every frame must be torn down.
## Expected values are bash's, or shish's where only the status differs.

_sh=$(readlink /proc/$$/exe 2>/dev/null)
[ -x "$_sh" ] || _sh=shish

# t STATUS EXPECTED SCRIPT
t() {
  _out=$("$_sh" -c "$3" 2>/dev/null)
  _st=$?
  assert_equal "$2" "$_out" "output of: $3"
  assert_equal "$1" "$_st" "status of: $3"
}

## syntax errors inside eval, $( ), subshells and functions
t 0 'after' '(eval ")"; echo no); echo after'
t 0 'after' '(eval "if"; echo no); echo after'
t 0 'after' '(eval "for ; do"; echo no); echo after'
t 0 'after' '(eval "case x in"; echo no); echo after'
t 0 'after' '(eval "a() {"; echo no); echo after'
t 0 'after' '(eval "|"; echo no); echo after'
t 0 'after' '(eval "x && && y"; echo no); echo after'
t 0 'after' '(eval "{ { {"; echo no); echo after'
t 0 'after' '(eval "done"; echo no); echo after'
t 0 'after' '(eval "fi"; echo no); echo after'
t 0 '[]' 'x=$(eval "("; echo no); echo "[$x]"'
t 0 'after' 'f() { eval ")"; echo no; }; (f; echo no); echo after'
t 0 '1
2' 'for i in 1 2; do (eval "("); echo $i; done'
t 0 'one
after' '(eval "echo one
)
echo no"); echo after'
t 0 'after' '(eval "eval '\''('\''; echo no"; echo no); echo after'
t 0 't
after' '(trap "echo t" EXIT; eval "("; echo no); echo after'
t 1 '' 'eval "("; echo no'
t 1 '' 'f() { eval "if"; }; f; echo no'
t 0 'caught' 'set -e; (eval "(") || echo caught'

## exit and set -e through nested frames
t 0 '3
0' '( ( (exit 3); echo $? ); echo $? )'
t 0 '4' '(x=$( (exit 4) ); echo $?)'
t 0 '5' 'f() { g; echo no; }; g() { h; echo no; }; h() { exit 5; }; (f; echo no); echo $?'
t 0 '6' '(for i in 1; do while :; do case x in x) if true; then { exit 6; }; fi;; esac; done; done; echo no); echo $?'
t 1 '' 'set -e; f() { (false; echo no); echo no2; }; f; echo no3'
t 1 '' 'set -e; x=$(true; false; echo no); echo no'
t 0 'yes
yes2' 'set -e; (set +e; false; echo yes); echo yes2'
t 1 '' 'set -e; { false; echo no; } ; echo no'
t 1 '' 'set -e; case a in a) false;; esac; echo no'
t 1 '' 'set -e; for i in 1; do false; done; echo no'
t 0 '0' '(exit 7) | cat; echo $?'
t 0 '8' '(true && exit 8); echo $?'
t 0 '9' '(false || exit 9); echo $?'
t 0 'b
a
2' '(trap "echo a" EXIT; (trap "echo b" EXIT; exit 1); exit 2); echo $?'
t 0 '3' '(trap "exit 3" EXIT; trap; exit 1) >/dev/null; echo $?'
t 0 '4' 'f() { trap "echo never" INT; return 4; }; f; echo $?'

## expansion errors stop the command and what follows
t 0 'after' '(echo a ${u?} b; echo no) 2>/dev/null; echo after'
t 0 'after' '(a=${u?}; echo no) 2>/dev/null; echo after'
t 0 'after' '(f() { echo no; }; f ${u?}; echo no) 2>/dev/null; echo after'
t 0 'after' '(set -u; for i in $u; do echo no; done; echo no) 2>/dev/null; echo after'
t 0 'after' '(: ${u:?} && echo no || echo no) 2>/dev/null; echo after'
t 0 'after' '(if ${u?}; then echo no; fi; echo no) 2>/dev/null; echo after'
t 0 'after' '(while ${u?}; do echo no; done; echo no) 2>/dev/null; echo after'
t 0 '[]' 'x=$(y=${u?}; echo no) 2>/dev/null; echo "[$x]"'
t 0 'after' '(readonly r=1; r=2; echo no) 2>/dev/null; echo after'
t 0 'after' '(readonly r=1; export r=2; echo no) 2>/dev/null; echo after'

## break, continue and return in odd places
t 0 'end' 'for i in 1 2; do trap "continue" USR1; kill -USR1 $$; echo no; done; echo end'
t 0 'end' 'for a in 1 2; do for b in 1 2; do for c in 1 2; do eval "break 3"; done; echo no; done; echo no; done; echo end'
t 0 'end 2' 'for a in 1 2; do for b in 1 2; do eval "continue 2"; done; echo no; done; echo end $a'
t 0 '3' 'f() { while :; do until false; do return 3; done; done; }; f; echo $?'
t 0 '4' 'f() { case x in x) return 4;; esac; echo no; }; f; echo $?'
t 0 '5' 'f() { return 5 && echo no; echo no; }; f; echo $?'
t 0 '6' 'f() { ! return 6; echo no; }; f; echo $?'
t 0 '8' 'g() { return 1; }; f() { g || return 8; echo no; }; f; echo $?'

## deep recursion and repetition (no leaked frames)
t 0 '3000' 'i=0; while [ $i -lt 3000 ]; do i=$((i+1)); (exit 1); done; echo $i'
t 0 '3000' 'i=0; while [ $i -lt 3000 ]; do i=$((i+1)); f() { return 1; }; (f) ; x=$(exit 2); done; echo $i'
t 0 '2000 5' 'i=0; while [ $i -lt 2000 ]; do i=$((i+1)); (f() { exit 5; }; f); done; echo $i $?'
t 0 '1000' 'i=0; while [ $i -lt 1000 ]; do i=$((i+1)); (eval "(") 2>/dev/null; (: ${u?}) 2>/dev/null; done; echo $i'
t 0 '2000' 'i=0; while [ $i -lt 2000 ]; do i=$((i+1)); for j in 1; do eval continue; done; done; echo $i'
t 0 '3' 'f() { if [ $1 -gt 0 ]; then ( f $(($1-1)) ); return $?; fi; exit 3; }; (f 40); echo $?'
t 0 '4' 'f() { if [ $1 -gt 0 ]; then f $(($1-1)) || return; fi; return 4; }; f 200; echo $?'

## syntax errors that once crashed the parser
t 0 'after' '(eval "a() {"; echo no); echo after'
t 0 'after' '(eval "f() f() }"; echo no); echo after'
t 1 '' 'eval "a() {"; echo no'

## signals and traps that leave
t 3 'x' 'trap "exit 3" INT; (kill -INT $$; echo x); echo no'
t 0 'x
int
y' 'trap "echo int" INT; (kill -INT $$; echo x); echo y'
t 4 '' 'trap "exit 4" TERM; x=$(kill -TERM $$; echo x); echo no'
t 5 '' 'trap "exit 5" USR1; while :; do (kill -USR1 $$); done; echo no'
t 0 '6' 'trap "return 6" USR1; f() { kill -USR1 $$; echo no; }; f; echo $?'
t 0 'end' 'trap "break" USR1; while :; do kill -USR1 $$; done; echo end'
t 7 '' 'trap "exit 7" USR1; eval "kill -USR1 \$\$; echo no"; echo no'
t 1 '' 'trap "eval "("" USR1; (kill -USR1 $$; :); echo end'

summary
