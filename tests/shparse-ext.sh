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

  src='cat <<<x
tee >(cat) < <(ls)'
  assert_equal "$src" "$("$SHPARSE" -c "$src" | node "$SHAST" -)" "shast.js keeps the lines around a here-string"
fi

summary
