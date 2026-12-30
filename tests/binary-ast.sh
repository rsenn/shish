DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Only registered for -DBUILD_BINARY_AST=ON -DBUILD_SHPARSE=ON builds (CMakeLists.txt), which also
## pass SHISH_BIN, SHPARSE_BIN and SHFORMAT_BIN. A binary AST is made by "shparse -S", run by
## shish, printed back as script text by shformat and as JSON by "shparse -D".
SH=${SHISH_BIN:?}
SHPARSE=${SHPARSE_BIN:?}
SHFORMAT=${SHFORMAT_BIN:?}
W=${TMPDIR:-/tmp}/binary-ast.$$
mkdir -p "$W" || exit 1

cat >"$W/s.sh" <<'__EOF__'
f() { echo "f1 $1"; }
f a
f() { echo "f2 $1"; }
f b
unset -f f
for i in 1 2 3; do echo "i=$i"; done | tr i I
x=$(echo sub); echo "x=$x"
trap 'echo bye' EXIT
case $x in s*) echo matched;; esac
exit 7
__EOF__

"$SHPARSE" -S -o "$W/s.ast" "$W/s.sh"
assert_equal 0 "$?" "shparse -S writes the binary AST"

printf '\0AST\2' >"$W/magic"
dd if="$W/s.ast" bs=5 count=1 2>/dev/null | cmp -s - "$W/magic"
assert_equal 0 "$?" "the blob starts with the magic"

want=$("$SH" "$W/s.sh" 2>&1); want_rc=$?
got=$("$SH" "$W/s.ast" 2>&1); got_rc=$?
assert_equal "$want" "$got" "shish runs a binary AST file like the script"
assert_equal "$want_rc" "$got_rc" "shish passes the exit status of the binary AST"
assert_equal 7 "$got_rc" "the exit status is the script's"

got=$("$SHPARSE" -S "$W/s.sh" | "$SH" 2>&1)
assert_equal "$want" "$got" "shish runs a binary AST from stdin"

got=$("$SH" -c 'echo plain' 2>&1)
assert_equal plain "$got" "a script is still parsed as text"

assert_equal "$("$SHFORMAT" "$W/s.sh")" "$("$SHFORMAT" "$W/s.ast")" "shformat prints a binary AST like the script"

"$SHPARSE" -P "$W/s.sh" >"$W/direct.json"
"$SHPARSE" -S -P "$W/s.sh" | "$SHPARSE" -D -P >"$W/round.json"
cmp -s "$W/direct.json" "$W/round.json"
assert_equal 0 "$?" "shparse -S then -D gives the JSON of parsing the script"

## a stream: "\0AST\4", then one inline blob per command behind its length, then a 0
"$SHPARSE" -T -o "$W/t.ast" "$W/s.sh"
printf '\0AST\4' >"$W/magic"
dd if="$W/t.ast" bs=5 count=1 2>/dev/null | cmp -s - "$W/magic"
assert_equal 0 "$?" "shparse -T writes the stream magic"
assert_equal "$want" "$("$SH" "$W/t.ast" 2>&1)" "shish runs a stream like the script (functions live across chunks)"
assert_equal "$want_rc" "$("$SH" "$W/t.ast" >/dev/null 2>&1; echo $?)" "shish passes the exit status of a stream"
assert_equal "$("$SHFORMAT" "$W/s.sh")" "$("$SHFORMAT" "$W/t.ast")" "shformat prints a stream like the script"
"$SHPARSE" -T -P "$W/s.sh" | "$SHPARSE" -D -P >"$W/tround.json"
cmp -s "$W/direct.json" "$W/tround.json"
assert_equal 0 "$?" "shparse -T then -D gives the JSON of parsing the script"

assert_equal "a" "$("$SHPARSE" -T -c 'echo a; exit 3; echo b' | "$SH" 2>&1)" "exit in a stream skips the chunks after it"

## a command runs when its chunk has arrived, not when the stream has ended
"$SHPARSE" -T -c 'echo one' >"$W/a.ast"
"$SHPARSE" -T -c 'echo two' >"$W/b.ast"
{ head -c -1 "$W/a.ast"; sleep 1; tail -c +6 "$W/b.ast"; } | "$SH" >"$W/live.out" 2>&1 &
sleep 0.5
assert_equal one "$(cat "$W/live.out")" "the first command ran while the second chunk was still to come"
wait
assert_equal "one
two" "$(cat "$W/live.out")" "the second chunk ran when it arrived"

## a chunk cut short or broken: the commands before it ran, then an error and status 2
{ head -c -1 "$W/a.ast"; printf '\005garbage'; } | "$SH" >"$W/bad.out" 2>&1
assert_equal 2 "$?" "a broken chunk ends the run with status 2"
assert_match "$(cat "$W/bad.out")" 'one*not a valid binary AST' "the command before a broken chunk has run"
head -c 6 "$W/a.ast" | "$SH" >/dev/null 2>&1
assert_equal 2 "$?" "a stream cut inside a chunk is an error"

## options may follow the script name
assert_equal "$("$SHPARSE" -C -P -m "$W/s.sh")" "$("$SHPARSE" "$W/s.sh" -C -P -m)" "shparse takes options after the script name"
assert_equal "$("$SHPARSE" -n -m -w 4 "$W/s.sh")" "$("$SHPARSE" "$W/s.sh" -nm -w 4)" "shparse takes a cluster and an option with a value after the script name"

## -w NUM|STR is the indent, -l COLS keeps what fits on one line
printf 'echo a\n' >"$W/w.sh"
TAB=$(printf '\t')
assert_equal "$("$SHPARSE" -P "$W/w.sh" | sed "s/  /$TAB/g")" "$("$SHPARSE" -P -w "$TAB" "$W/w.sh")" "shparse -w takes a string"
assert_equal "$("$SHPARSE" -P -w 0 "$W/w.sh")" "$("$SHPARSE" -P -l 100000 "$W/w.sh")" "shparse -l wider than the document gives one line"
printf 'echo a b\nc | d\n' >"$W/f.sh"
assert_equal "$("$SHPARSE" -P "$W/f.sh")" "$("$SHPARSE" -P -l 1 "$W/f.sh")" "shparse -l 1 is the indented form"
assert_equal "$("$SHPARSE" -r both "$W/f.sh" | tail -n 3)" "$("$SHPARSE" -r both -l 1 "$W/f.sh" | tail -n 3)" "shparse -l keeps the depth across ranges"
printf 'case x in a) ;; esac\necho z\n' >"$W/e.sh"
assert_equal ']' "$("$SHPARSE" -P -l 1 "$W/e.sh" | tail -n 1)" "shparse -l keeps the depth across empty containers"
assert_equal "$("$SHPARSE" -m "$W/s.sh")" "$("$SHPARSE" -l 40 "$W/s.sh" | sed 's/^ *//; s/\([:,]\) /\1/g; s/\([{[]\) /\1/g; s/ \([]}]\)/\1/g' | tr -d '\n')" "shparse -l only changes the layout"
assert_equal 0 "$("$SHPARSE" -l 60 "$W/s.sh" | awk 'length($0) > 60 && /[{[]/ && /[]}],?$/ { n++ } END { print n + 0 }')" "shparse -l 60 leaves no container that runs past the width"
assert_match "$("$SHPARSE" -m -- -n 2>&1 </dev/null)" '*-n*No such file*' "shparse keeps what follows -- an operand"

## inline strings: no atom table, told apart by the magic
"$SHPARSE" -I -o "$W/i.ast" "$W/s.sh"
printf '\0AST\3' >"$W/magic"
dd if="$W/i.ast" bs=5 count=1 2>/dev/null | cmp -s - "$W/magic"
assert_equal 0 "$?" "shparse -I writes the inline-strings magic"
assert_equal "$want" "$("$SH" "$W/i.ast" 2>&1)" "shish runs a binary AST with inline strings"
"$SHPARSE" -I -P "$W/s.sh" | "$SHPARSE" -D -P >"$W/iround.json"
cmp -s "$W/direct.json" "$W/iround.json"
assert_equal 0 "$?" "shparse -I then -D gives the JSON of parsing the script"

## branches: a multi-line test is one list node, empty and multi-command bodies survive
printf 'if echo a\nfalse\nthen echo yes\n echo y2\nelse echo no\nfi\nif true; then fi\nwhile false\nfalse\ndo :; done\n' >"$W/b.sh"
assert_match "$("$SHPARSE" -m -P "$W/b.sh")" '*"test":{"kind":"list"*"stra":"false"*' "the JSON keeps every command of a multi-line test"
"$SHPARSE" -S -o "$W/b.ast" "$W/b.sh"
assert_equal "$("$SH" "$W/b.sh" 2>&1)" "$("$SH" "$W/b.ast" 2>&1)" "if and while run the same from a binary AST"
assert_equal "$("$SHFORMAT" "$W/b.sh")" "$("$SHFORMAT" "$W/b.ast")" "their branches read back as parsed"

printf '\0AST\2\377' >"$W/bad.ast"
OUT=$("$SH" "$W/bad.ast" 2>&1); RC=$?
assert_equal 2 "$RC" "shish rejects a corrupt blob with status 2"
assert_match "$OUT" '*not a valid binary AST*' "shish says why"
"$SHFORMAT" "$W/bad.ast" >/dev/null 2>&1
assert_equal 1 "$?" "shformat rejects a corrupt blob"
"$SHPARSE" -D "$W/s.sh" >/dev/null 2>&1
assert_equal 1 "$?" "shparse -D rejects script text"

## a closed stdout is an error, not a crash
"$SHPARSE" -c x >&- 2>/dev/null
assert_equal 1 "$?" "shparse with stdout closed"
"$SHPARSE" --help >&- 2>/dev/null
assert_equal 1 "$?" "shparse --help with stdout closed"
"$SHPARSE" -S -o "$W/closed.ast" -c x >&-
assert_equal 0 "$?" "shparse -o needs no stdout"

## tools/shast.js: the JSON of "shparse" back to the bytes of "shparse -S", needs a JS runtime
JS=$(command -v node || command -v qjsm || command -v bun)

if [ -n "$JS" ]; then
  SHAST=$DIR/../tools/shast.js

  cat >"$W/q.sh" <<'__EOF__'
unset x
set -- "$x"; echo "n=$#"
A=1 B=2 env true >/dev/null; C=3; echo "$C"
if false
true
then echo t; echo t2
elif :; then :; else echo e; fi; if true; then fi; until true
do :; done
! false; ! true | false; echo $?; ! { echo n1; echo n2; }
{ time -p true | true; time ! false; } 2>/dev/null; echo $?
unset u; echo "${u:-d e}" ${u-} ${u:-$C${u:-f}} ${#C}
v=r; echo one >"$v".o 2>&1; cat <"$v.o"; rm "$v".o; cat <<E; cat <<-'F'
body $v
E
raw $v
F
case b in a|b) echo ab; echo ab2;; c) ;; *) echo no;; esac
true && false || echo or; echo $(( (C + 2) * C - -C < 1 || C && 2 ))
: $(( C += 2 << 1 )) $(( C ? C : 0 )); echo "$C"
set -- "$x" "$x"y a"$x" ''$x a''$x; echo "n=$# [$1] [$2] [$3]"
(sleep 0.1; echo bg) & wait
for i in; do echo never; done; for k in 1 2; do echo "k=$k"; done
cat <<EOF
here $x
EOF
__EOF__

  ## ";&" through the JSON and the JS tools, when built with ENABLE_POSIX_2024
  if (eval 'case a in a) ;& esac') 2>/dev/null; then
    printf 'case a in a) echo 1 ;& b) echo 2\n;&\nc) echo 3;; esac\n' >"$W/ft.sh"
    "$SHPARSE" -S -P -o "$W/ft.ast" "$W/ft.sh"
    "$SHPARSE" -P -o "$W/ft.json" "$W/ft.sh"
    assert_match "$(cat "$W/ft.json")" '*"fallthru": 1*' 'the JSON marks a ";&" clause'
    "$JS" "$SHAST" -b -o "$W/ft2.ast" "$W/ft.json"
    cmp -s "$W/ft.ast" "$W/ft2.ast"
    assert_equal 0 "$?" 'shast.js -b writes ";&" as shparse -S does'
    assert_equal "$(cat "$W/ft.json")" "$("$SHPARSE" -D -P "$W/ft2.ast")" "and it reads back"
    "$JS" "$SHAST" -j "$W/ft.ast" | "$JS" "$SHAST" >"$W/ft3.sh"
    assert_equal "$("$SHFORMAT" "$W/ft.sh")" "$("$SHFORMAT" "$W/ft3.sh")" 'shast.js -j and -s keep ";&"'
    "$SHPARSE" "$W/ft.sh" | "$JS" "$SHAST" --layout >"$W/ft4.sh"
    assert_equal "$(head -2 "$W/ft.sh")" "$(head -2 "$W/ft4.sh")" 'shast.js --layout keeps ";&" in place'
    assert_match "$("$JS" "$SHAST" -d -f "$W/ft.ast")" '*fallthru*' "shast.js -d shows the flag"
  fi

  "$SHPARSE" -S -P -o "$W/q.ast" "$W/q.sh"
  "$SHPARSE" -P -o "$W/q.json" "$W/q.sh"
  "$JS" "$SHAST" -b -o "$W/q2.ast" "$W/q.json"
  assert_equal 0 "$?" "shast.js turns the JSON into a binary AST"
  printf 'a\ncat <<<"$a"\n' >"$W/x.sh"
  printf 'a\n\tdiff x >(cat)\n' >"$W/y.sh"
  assert_match "$(SHPARSE=$SHPARSE "$JS" "$SHAST" -b "$W/x.sh" 2>&1)" '*x.sh:2:5: *here-string*' "shast.js -b names where a here-string is"
  assert_match "$(SHPARSE=$SHPARSE "$JS" "$SHAST" -T "$W/y.sh" 2>&1)" '*y.sh:2:9: *process substitution*' "shast.js -T names where a process substitution is"
  cmp -s "$W/q.ast" "$W/q2.ast"
  assert_equal 0 "$?" "it is byte-identical to the one shparse -S writes"
  assert_equal "$("$SH" "$W/q.sh" 2>&1)" "$("$SH" "$W/q2.ast" 2>&1)" "shish runs it like the script, quoted empties included"

  "$JS" "$SHAST" -j -m "$W/q.ast" | "$JS" "$SHAST" -b >"$W/q3.ast"
  cmp -s "$W/q.ast" "$W/q3.ast"
  assert_equal 0 "$?" "binary -> JSON -> binary gives the same bytes"
  SHPARSE=$SHPARSE "$JS" "$SHAST" -b "$W/q.sh" >"$W/sq.ast"
  assert_equal "$("$SH" "$W/q.sh" 2>&1)" "$("$SH" "$W/sq.ast" 2>&1)" "shast.js -b takes a script"
  SHPARSE=$SHPARSE "$JS" "$SHAST" -b <"$W/q.sh" >"$W/sq2.ast"
  assert_equal "$("$SH" "$W/q.sh" 2>&1)" "$("$SH" "$W/sq2.ast" 2>&1)" "and a script on stdin"
  "$SHPARSE" -I -P -o "$W/qi.ast" "$W/q.sh"
  "$JS" "$SHAST" -b -I -o "$W/qi2.ast" "$W/q.json"
  cmp -s "$W/qi.ast" "$W/qi2.ast"
  assert_equal 0 "$?" "shast.js -I is byte-identical to shparse -I"
  "$JS" "$SHAST" -j -m "$W/qi.ast" | "$JS" "$SHAST" -b >"$W/q4.ast"
  cmp -s "$W/q.ast" "$W/q4.ast"
  assert_equal 0 "$?" "inline blob -> JSON -> atom-table blob"
  cat >"$W/e.sh" <<'__EOF__'
v=x n=v; eval a=\$$n; echo "$a" "`echo \"\\\\\" \$v`" "${u-' '}" `echo \`echo \$v\``
__EOF__
  "$SHPARSE" -P "$W/e.sh" | "$JS" "$SHAST" >"$W/e2.sh"
  assert_equal "$("$SH" "$W/e.sh" 2>&1)" "$("$SH" "$W/e2.sh" 2>&1)" "shast.js -s keeps escapes: \\\$\$n, backquotes, quoted \${u-}"
  for o in -5 -n "-5 -n"; do
    "$SHPARSE" $o -P "$W/e.sh" | "$JS" "$SHAST" >"$W/e3.sh"
    assert_equal "$("$SH" "$W/e.sh" 2>&1)" "$("$SH" "$W/e3.sh" 2>&1)" "shast.js reads what shparse $o writes"
  done
  printf '# one\necho a # two\n# three\n' >"$W/m.sh"
  "$SHPARSE" -C -S -o "$W/m.ast" "$W/m.sh"
  "$SHPARSE" -C "$W/m.sh" >"$W/m.json"
  assert_equal "$(cat "$W/m.json")" "$("$SHPARSE" -D "$W/m.ast")" "shparse -C keeps the comments in a binary AST"
  assert_match "$(cat "$W/m.json")" '*# one*# two*# three*' "shparse -C writes the comments into the JSON"
  printf '#!/bin/sh\n# a\n# b\n  # c\n  # d\n' >"$W/k.sh"
  assert_match "$("$SHPARSE" -C -P -m "$W/k.sh")" '*"#!/bin/sh"*"# a\\n# b"*"# c\\n  # d"*' "shparse -C makes one comment of successive lines in a column"
  assert_equal a "$("$SH" "$W/m.ast")" "shish runs a binary AST with comments"
  "$JS" "$SHAST" -b -o "$W/m2.ast" "$W/m.json"
  assert_equal "$(cat "$W/m.json")" "$("$SHPARSE" -D "$W/m2.ast")" "shast.js -b writes the comments"
  printf 'if a; then # x\n  b\n  # y\nfi\n' >"$W/i.sh"
  "$SHPARSE" -C -P "$W/i.sh" | "$JS" "$SHAST" >"$W/i2.sh"
  assert_match "$(cat "$W/i2.sh")" '*then*# x*b*# y*fi*' "shast.js -s keeps a comment inside its list"
  printf 'a  b   c\n\n\nif d; then e   # f\nfi\ncat <<A; \\\ncat <<B\none\nA\ntwo\nB\n' >"$W/l.sh"
  assert_equal "$(head -5 "$W/l.sh")" "$("$SHPARSE" -C "$W/l.sh" | "$JS" "$SHAST" --layout | head -5)" "shast.js --layout puts the words back on their lines and columns"
  "$SHPARSE" -C -P "$W/l.sh" >"$W/l.json"
  "$SHPARSE" -C "$W/l.sh" | "$JS" "$SHAST" --layout >"$W/l2.sh"
  assert_equal "$(cat "$W/l.json")" "$("$SHPARSE" -C -P "$W/l2.sh")" "shast.js --layout keeps the tree"
  echo 'echo ran >"$1"' >"$W/n.sh"
  "$SHPARSE" -S -o "$W/n.ast" "$W/n.sh"
  "$SH" -n "$W/n.ast" "$W/ran"
  assert_equal "" "$(cat "$W/ran" 2>/dev/null)" "shish -n runs nothing of a binary AST"
  # only a shish with ENABLE_TRACE writes a trace
  SHISH="$SH" "$JS" "$SHAST" -t -o "$W/n.trace" "$W/n.ast"
  if [ -s "$W/n.trace" ]; then
    assert_match "$(cat "$W/n.trace")" "*sh.binary*echo ran*" "shast.js -t traces the commands of a binary AST"
  fi
  echo keep >"$W/keep"
  assert_match "$("$SHPARSE" -o "$W/keep" "$W/m.sh" --help)" "usage:*-C*" "shparse --help works after the script name"
  assert_equal keep "$(cat "$W/keep")" "shparse --help leaves the -o file alone"
  "$JS" "$SHAST" -d "$W/qi.ast" >"$W/qi.dump"
  assert_match "$(cat "$W/qi.dump")" '*string *never*' "shast.js -d shows inline strings"
  "$SHPARSE" -S -o "$W/l.ast" -c "echo 'a b' \"\${x:-d}\" 2>&1"
  "$JS" "$SHAST" -d "$W/l.ast" >"$W/l.dump"
  assert_match "$(cat "$W/l.dump")" "*string *'a b' *1:6 *@5*" "shast.js -d shows a quoted string as shell text"
  assert_match "$(cat "$W/l.dump")" '*redirect *OUT|DUP fd=2 *' "shast.js -d names the flag bits of a redirection"
  assert_match "$(cat "$W/l.dump")" '*(4)*' "shast.js -d shows the count of a list"
  assert_nomatch "$(cat "$W/l.dump")" '*.args[[]*' "shast.js -d leaves the member names out"
  assert_nomatch "$(cat "$W/l.dump")" '*name,loc*' "shast.js -d leaves the record flags out"
  "$JS" "$SHAST" -d --show-flags "$W/l.ast" >"$W/f.dump"
  assert_match "$(cat "$W/f.dump")" '*redirect *word OUT|DUP fd=2 *' "shast.js -d --show-flags shows the record flags"
  "$JS" "$SHAST" -d --node-names "$W/l.ast" >"$W/n.dump"
  assert_match "$(cat "$W/n.dump")" '*N_SIMPLECMD*' "shast.js --node-names shows the enum names"
  assert_nomatch "$(cat "$W/n.dump")" '*simple_command*' "shast.js --node-names replaces the JSON names"
  "$JS" "$SHAST" -d --node-names=column "$W/l.ast" >"$W/c.dump"
  assert_match "$(cat "$W/c.dump")" '*N_SIMPLECMD *simple_command*' "shast.js --node-names=column adds a column"
  assert_match "$(cat "$W/c.dump")" '*001 *1 record follows*' "shast.js --node-names=column shows a count in that column"
  "$JS" "$SHAST" -d --number-branches "$W/l.ast" >"$W/b.dump"
  assert_match "$(cat "$W/b.dump")" '*├─1─word*└─4─redirect*' "shast.js --number-branches numbers the items of a list"
  assert_nomatch "$(cat "$W/l.dump")" '*─1─*' "shast.js -d numbers nothing by default"
  "$JS" "$SHAST" -s "$W/q.ast" >"$W/printed.sh"
  "$SHPARSE" -S -P -o "$W/printed.ast" "$W/printed.sh"
  assert_equal "$("$SH" "$W/q.ast" 2>&1)" "$("$SH" "$W/printed.ast" 2>&1)" "shast.js -s prints a script that does the same"
  "$JS" "$SHAST" -d "$W/q.ast" >"$W/src.dump"
  assert_match "$(cat "$W/src.dump")" '*parameter_expansion *${u:-d e}*' "shast.js -d shows the shell text of a word part"
  "$JS" "$SHAST" -k "$W/l.ast" >"$W/k.dump"
  assert_match "$(cat "$W/k.dump")" '*flag=0x2 stra=#*' "shast.js -k shows key=value"
  assert_match "$(cat "$W/k.dump")" '*.args[[]3[]] .rdir[[]1[]]*' "shast.js -k names the members of the lists"
  "$JS" "$SHAST" -d "$W/q.ast" >"$W/q.dump"
  ROOT=$(sed -n 's/.* root @\([0-9a-f]*\).*/\1/p' "$W/q.dump")
  LAST=$(sed -n "s/^\($ROOT\) .* root\\[[0-9]*\\]\$/\1/p" "$W/q.dump")
  assert_match "$(head -1 "$W/q.dump")" '0000  000 101 123 124 002 *magic' "shast.js -d starts with the magic frame"
  assert_equal "$ROOT" "$LAST" "shast.js -d: the root field points at a list"
  ## --stats: a summary of the tree, the same for the binary AST and for its JSON
  "$JS" "$SHAST" --stats "$W/s.ast" >"$W/stats.bin"
  "$SHPARSE" "$W/s.sh" | "$JS" "$SHAST" --stats >"$W/stats.json"
  assert_match "$(cat "$W/stats.bin")" '*binary AST version 2*' "shast.js --stats says what the binary AST is"
  assert_match "$(cat "$W/stats.bin")" '*== nodes ==*simple_command*== commands ==*== atoms ==*== parameter expansions ==*== assignments ==*' "shast.js --stats has its sections"
  assert_equal "$(sed -n '/^== nodes ==/,$p' "$W/stats.bin")" "$(sed -n '/^== nodes ==/,$p' "$W/stats.json")" "shast.js --stats counts the same from the binary AST and from its JSON"
  assert_match "$(cat "$W/stats.bin")" '*  exit * 1 *' "shast.js --stats counts the commands by name"
  assert_match "$(cat "$W/stats.bin")" '*$x *$0-9 *' "shast.js --stats names the form of a parameter expansion"
  "$JS" "$SHAST" --stats=json -m "$W/s.ast" >"$W/stats.js"
  assert_match "$(cat "$W/stats.js")" '{"info":{"bytes":*"nodes":*"kinds":[[][[]"*' "shast.js --stats=json writes JSON"
  "$JS" "$SHAST" --stats --top 0 "$W/s.ast" >/dev/null 2>&1
  assert_equal 2 "$?" "shast.js --top 0 is a usage error"

  ## a stream ("shparse -T") is read like a blob
  assert_equal "$("$JS" "$SHAST" -j "$W/s.ast")" "$("$JS" "$SHAST" -j "$W/t.ast")" "shast.js -j gives the same tree for a stream and for a blob"
  assert_equal "$("$JS" "$SHAST" -s "$W/s.ast")" "$("$JS" "$SHAST" -s "$W/t.ast")" "shast.js -s prints a stream like a blob"
  "$JS" "$SHAST" -d "$W/t.ast" >"$W/t.dump"
  assert_match "$(cat "$W/t.dump")" '*stream magic*chunk #0 *chunk #1 *' "shast.js -d lists the chunks of a stream"
  assert_match "$("$JS" "$SHAST" --stats "$W/t.ast")" '*binary AST version 4 (a stream of * chunks)*' "shast.js --stats names a stream"
  head -c 30 "$W/t.ast" >"$W/cut.ast"
  "$JS" "$SHAST" -j "$W/cut.ast" >/dev/null 2>&1
  assert_equal 1 "$?" "shast.js -j rejects a stream cut short"

  ## -T writes the stream "shparse -T" writes (without positions, which the JSON does not carry whole)
  "$SHPARSE" -T -P -o "$W/tp.ast" "$W/s.sh"
  "$SHPARSE" -P -m "$W/s.sh" | "$JS" "$SHAST" -T -P -o "$W/tj.ast"
  cmp -s "$W/tp.ast" "$W/tj.ast"
  assert_equal 0 "$?" "shast.js -T -P writes the bytes of shparse -T -P"
  assert_equal "$want" "$("$SH" "$W/tj.ast" 2>&1)" "shish runs the stream shast.js wrote"
  "$SHPARSE" -m "$W/s.sh" | "$JS" "$SHAST" -T -o "$W/tl.ast"
  assert_equal "$want" "$("$SH" "$W/tl.ast" 2>&1)" "shish runs a stream shast.js wrote with positions"
  assert_equal "$("$JS" "$SHAST" -j -m "$W/t.ast")" "$("$JS" "$SHAST" -j -m "$W/tl.ast")" "shast.js -T then -j gives the tree back"
  assert_equal 1 "$("$JS" "$SHAST" -j -w 0 "$W/t.ast" | wc -l)" "shast.js -w 0 writes one line"
  assert_match "$("$JS" "$SHAST" -j -w 0 "$W/t.ast")" '*\"kind\": \"*' "shast.js -w 0 keeps the spaces"
  assert_nomatch "$("$JS" "$SHAST" -j -m "$W/t.ast")" '*\"kind\": \"*' "shast.js -m has none"

  ## a string and a blob longer than a JavaScript call takes arguments
  awk 'BEGIN { printf "x=\047"; for(i = 0; i < 200000; i++) printf "a"; print "\047; echo ${#x}" }' >"$W/long.sh"
  for o in -b -T; do
    "$SHPARSE" -m "$W/long.sh" | "$JS" "$SHAST" $o -o "$W/long.ast"
    assert_equal 200000 "$("$SH" "$W/long.ast" 2>&1)" "shast.js $o writes a 200000 byte string"
  done

  ## a reader that quits early is not an error (EPIPE)
  i=0; while [ $i -lt 3000 ]; do i=$((i+1)); echo "echo \"\$x $i\""; done >"$W/big.sh"
  "$SHPARSE" -S -o "$W/big.ast" "$W/big.sh"
  EP=$( ($JS "$SHAST" -j "$W/big.ast" | head -1 >/dev/null) 2>&1)
  assert_equal "" "$EP" "shast.js is quiet when the reader of its output quits early"
else
  report "shast.js (no node, qjsm or bun to run it)" 0
fi

## fixes/509: a syntax error fails shparse, whatever the output
printf 'echo a; )\n' >"$W/err.sh"
"$SHPARSE" "$W/err.sh" >/dev/null 2>&1
assert_equal 1 "$?" "shparse fails on a syntax error"

## fixes/527: a node that lacks a required string is a bad blob, not a crash in the reader
printf 'for i in a; do :; done\n' | "$SHPARSE" -S >"$W/c.ast"
assert_equal " 18" "$(od -An -tx1 -j 26 -N 1 "$W/c.ast")" "the for node's head is where the test expects it"
printf '\020' | dd of="$W/c.ast" bs=1 seek=26 conv=notrunc 2>/dev/null
"$SHPARSE" -D "$W/c.ast" >"$W/c.out" 2>/dev/null
assert_equal "1" "$?" "shparse -D rejects a for node without its variable name"
assert_equal "0" "$(wc -c <"$W/c.out" | tr -d ' ')" "and prints nothing"

## fixes/528: a word inside backquotes has the column of the script, not of the backquote text
printf 'echo a `echo bb` c\n' >"$W/bq.sh"
LOCS=$("$SHPARSE" -r loc "$W/bq.sh" | grep -o 'bq.sh:[0-9]*:[0-9]*' | tr '\n' ' ')
assert_equal "bq.sh:1:1 bq.sh:1:6 bq.sh:1:9 bq.sh:1:14 bq.sh:1:18 " "$LOCS" "the words inside backquotes are at their script columns"

# ";&" survives the binary AST and the printer
if (eval 'case a in a) ;& esac') 2>/dev/null; then
  printf 'case a in a) echo 1 ;& b) echo 2 ;; esac\n' >"$W/f.sh"
  "$SHPARSE" -S "$W/f.sh" >"$W/f.ast"
  assert_equal "$(printf '1\n2')" "$("$SH" "$W/f.ast")" ";& runs from a binary AST"
  "$SHFORMAT" "$W/f.sh" >"$W/f.fmt"
  assert_equal "$(printf '1\n2')" "$("$SH" "$W/f.fmt")" "shformat keeps ;&"
fi

rm -rf "$W"
summary
