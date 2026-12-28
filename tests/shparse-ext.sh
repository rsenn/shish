DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Only registered for -DBUILD_SHPARSE=ON builds (CMakeLists.txt), which also pass SHISH_BIN and
## SHPARSE_BIN. shparse also parses "<<<word", "<(list)" and ">(list)", shish does not.
SH=${SHISH_BIN:?}
SHPARSE=${SHPARSE_BIN:?}

parse() {
  "$SHPARSE" -m -P -c "$1" 2>&1
}

assert_match "$(parse 'cat <<<"$S"')" '*"redirect","flag":513,"word":?{"kind":"parameter_expansion"*' "a here-string is a redirection flagged 0x200"
assert_match "$(parse '3<<<z cat')" '*"redirect","flag":513,*"fdes":3*' "a here-string takes a descriptor number"
assert_match "$(parse 'cat <(ls)')" '*"command_substitution","flag":"0x200000"*"stra":"ls"*' "<(list) is flagged 0x200000"
assert_match "$(parse 'tee >(cat)')" '*"command_substitution","flag":"0x400000"*' ">(list) is flagged 0x400000"
assert_match "$(parse 'cat < <(ls)')" '*"redirect","flag":5,"word":?{"kind":"command_substitution","flag":"0x200000"*' "<(list) as a redirection target"
assert_match "$(parse 'echo a<(b)')" '*"stra":"a"},{"kind":"command_substitution","flag":"0x200000"*' "<(list) is part of its word"
assert_match "$(parse 'echo $(cat <<<x)')" '*"redirect","flag":513*' "also inside a command substitution"
assert_match "$(parse 'echo "<(c)"')" '*"stra":"<(c)"*' "quoted, it is plain text"
assert_nomatch "$(parse 'cat <<E
<(c) <<<x
E')" '*command_substitution*' "in a here-document, it is plain text"

# "function name [()] body" is a function definition like "name() body"
for src in 'function f { a; }' 'function f() { a; }' 'function f () ( a )' 'function a-b:c
{ x; } >o' 'x | function f { a; }'; do
  assert_match "$(parse "$src")" '*"kind":"function_definition"*' "$src defines a function"
done
assert_equal "$(parse 'f() { a; }')" "$(parse 'function f { a; }')" "and the same tree as f()"
for src in 'function() { a; }' 'function () { a; }' 'echo function f' '"function" f'; do
  assert_nomatch "$(parse "$src")" '*"name":"f"*' "$src does not define f"
done
"$SH" -c 'function f { :; }' >/dev/null 2>&1
assert_greater "$?" 0 "shish rejects function f"

# "name+=word" is an assignment, where an assignment may stand
assert_match "$(parse 'x+=b')" '*"vars":?{"kind":"word",*"stra":"x+=b"*' "name+=word is an assignment"
assert_match "$(parse 'a=1 x+="$y z" cmd')" '*"vars":*"stra":"x+="*"name":"y"*"args":*"stra":"cmd"*' "+= with a word, before a command"
assert_nomatch "$(parse 'echo x+=b')" '*"vars"*' "as an argument it is a word"
for src in 'a-b+=1' '1+=2' '"x"+=3' '\x+=4' 'x\+=5'; do
  assert_nomatch "$(parse "$src")" '*"vars"*' "$src is no assignment"
done
# skipped when built with ENABLE_POSIX_2024=OFF
if [ $'x' = x ]; then
  assert_match "$(parse "x=\$'a\\tb'")" '*"stra":"a\\tb"*' "\$'...' is decoded"
fi

for src in 'cat <<<x' 'cat <(ls)' 'tee >(cat)'; do
  "$SH" -c "$src" >/dev/null 2>&1
  assert_equal 1 "$?" "shish rejects $src"
  "$SHPARSE" -S -c "$src" >/dev/null 2>&1
  assert_equal 1 "$?" "shparse -S rejects $src"
done

# tools/shast.js prints the extensions back: the same text, and the same tree
if command -v node >/dev/null 2>&1; then
  SHAST="$DIR/../tools/shast.js"

  for src in 'cat <<<x' '3<<<"$S" cat' 'cat <<<x; echo a' 'diff <(sort a) <(sort b)' 'tee >(cat)' 'cat < <(ls)' \
    'ls > >(cat)' 'echo a<(b)' 'cat <( (ls) )'; do
    want=$("$SHPARSE" -m -P -c "$src")
    printed=$("$SHPARSE" -P -c "$src" | node "$SHAST" -)
    assert_equal "$want" "$("$SHPARSE" -m -P -c "$printed")" "shast.js keeps the tree of $src"
  done

  for src in 'cat <<<x' 'cat <(ls)' 'tee >(cat)'; do
    for mode in -b '-b -I' -T; do
      "$SHPARSE" -c "$src" | node "$SHAST" $mode >/dev/null 2>&1
      assert_equal 1 "$?" "shast.js $mode rejects $src"
    done
  done

  # --heredoc: the same output from a POSIX shell as here-strings give in bash
  # (the expected output is written out, so bash is not needed)
  heredoc() {
    printed=$("$SHPARSE" -P -c "$1" | node "$SHAST" --heredoc -)
    assert_nomatch "$printed" '*"<<<"*' "no here-string left in $1"
    assert_equal "$2" "$(sh -c "b='B  *'; y=Y; unset x; HOME=/h; $printed" 2>&1)" "--heredoc keeps the input of $1"
  }
  heredoc 'cat <<<x' x
  heredoc 'cat <<<"a $b c"' 'a B  * c'
  heredoc "cat <<<'a \$b \"c\"'" 'a $b "c"'
  heredoc 'cat <<<a\ b\$c' 'a b$c'
  heredoc 'cat <<<~/f' /h/f
  heredoc "cat <<<\${x:-'s q'\$y}" 's qY'
  heredoc "cat <<<\${x:-'\\ }'}" '\ }'
  heredoc 'cat <<<EOF' EOF
  heredoc 'cat <<<$(cat <<<"$(cat <<<$y)")' Y
  heredoc 'cat <<<a; cat <<<b' 'a
b'

  # --procsubst: named pipes, and nothing left to wait on them
  procsubst() {
    printed=$("$SHPARSE" -P -c "$1" | node "$SHAST" --procsubst -)
    assert_nomatch "$printed" '*"<("*' "no process substitution left in $1"
    assert_equal "$2" "$(sh -c "$printed" 2>&1)" "--procsubst keeps the output of $1"
  }
  procsubst 'cat <(echo a) <(echo b)' 'a
b'
  procsubst 'cat <(cat <(echo n))' n
  procsubst 'read v < <(echo keep); echo $v' keep
  procsubst 'cat <(echo a) && false <(echo b) || echo c' 'a
c'
  procsubst 'true <(echo never); echo t' t
  procsubst 'echo w | tee >(cat) >/dev/null | cat' w
  assert_match "$("$SHPARSE" -P -c 'x=<(a)' | node "$SHAST" --procsubst - 2>&1)" '*cannot keep*' "--procsubst rejects x=<(a)"

  if [ $'x' = x ]; then
    src="printf %s \$'a\\tb\\'c'"
    printed=$("$SHPARSE" -P -c "$src" | node "$SHAST" -)
    assert_equal "$("$SH" -c "$src")" "$(sh -c "$printed" 2>&1)" "shast.js prints a quote inside \$'...'"
  fi

  for src in 'x+=b' 'a=1 x+="$y z" cmd'; do
    printed=$("$SHPARSE" -P -c "$src" | node "$SHAST" -)
    assert_equal "$("$SHPARSE" -m -P -c "$src")" "$("$SHPARSE" -m -P -c "$printed")" "shast.js keeps the tree of $src"
    "$SHPARSE" -c "$src" | node "$SHAST" -b >/dev/null 2>&1
    assert_equal 1 "$?" "shast.js -b rejects $src"
  done

  # --append: the same values from a POSIX shell as "+=" gives in bash
  append() {
    printed=$("$SHPARSE" -P -c "$1" | node "$SHAST" --append -)
    assert_nomatch "$printed" '*+=*' "no += left in $1"
    assert_equal "$2" "$(sh -c "HOME=/h; y='B  *'; $printed" 2>&1)" "--append keeps the value of $1"
  }
  append 'x=a; x+=b; echo "$x"' ab
  append 'x=a; x+="c  $y"; echo "$x"' 'ac  B  *'
  append 'x=a; x+=$y; echo "$x"' 'aB  *'
  append 'x+=1; x+=; x+=2; echo "$x"' 12
  append 'x=p; x+=~/f; echo "$x"' p/h/f
  append 'x=a; x+=b sh -c "echo \$x"; echo "$x"' 'ab
a'
  assert_match "$("$SHPARSE" -P -c 'x+=~u' | node "$SHAST" --append - 2>&1)" '*cannot rewrite*' "--append rejects x+=~u"

  # --dollar-quotes: control characters spelled out, the same values
  t=$(printf '\t') e=$(printf '\033')
  dq() {
    printed=$("$SHPARSE" -P -c "$1" | node "$SHAST" --dollar-quotes -)
    assert_nomatch "$printed" "*[$e]*" "no raw escape byte left"
    assert_equal "$("$SH" -c "$1" | od -c)" "$(sh -c "$printed" 2>&1 | od -c)" "--dollar-quotes keeps the value"
  }
  dq "printf '[%s]' 'a${t}b' '${e}[1m' '-${e}' '100%${t}c\\d'"
  dq "x=\"p\$(echo q)${e}\" y=\${z:-'a${e}b'}; printf %s \"\$x\" \"\$y\""
  dq "v='*${t}?'; case \$v in '*${t}?') printf %s \"\${v#'*${t}'}\";; esac"
  dq "printf '[%s]' '${e}

'"
  printed=$("$SHPARSE" -P -c "printf %s 'a${t}b'" | node "$SHAST" --dollar-quotes -)
  assert_match "$printed" "*'a\\\\tb'*" "--dollar-quotes writes a tab as \\t"

  # a shell script as the input, told from JSON by its first character
  in=${TMPDIR:-/tmp}/shparse-ext.$$.sh
  printf '# c\ncat <<<x\n' >"$in"
  export SHPARSE
  printf 'if x\n' >"$in.bad"
  assert_match "$(node "$SHAST" "$in.bad" 2>&1)" "*$in.bad:*" "a syntax error names the script"
  rm -f "$in.bad"
  assert_equal x "$(node "$SHAST" --heredoc "$in" | sh)" "a script file is parsed with shparse"
  assert_equal 'echo a' "$(printf '\n echo   a\n' | node "$SHAST" -)" "a script on stdin"
  assert_match "$(node "$SHAST" -j -m "$in")" '*"flag":513,*' "-j writes the JSON of a script"
  assert_match "$(echo if | node "$SHAST" - 2>&1)" "*expecting 'then'*shparse failed*" "a syntax error is reported"
  rm -f "$in"

  src='cat <<<x
tee >(cat) < <(ls)'
  assert_equal "$src" "$("$SHPARSE" -c "$src" | node "$SHAST" -)" "shast.js keeps the lines around a here-string"
fi

summary
