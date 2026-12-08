DIR=$(dirname "${0}")
. "$DIR/common.sh"

## --ast-harness exists only in a build with -DBUILD_AST_HARNESS=ON. The blocked
## command sits in a function that is never called, so even a failing visitor
## cannot remove anything.
SH=${SHISH_BIN:-/proc/self/exe}

if "$SH" --help 2>&1 | grep -q -e --ast-harness; then
  S='f() { rm -rf /; }; echo hello'
  MARK=$(printf '\036')

  OUT=$(printf 'n\n' | "$SH" --ast-harness -c "$S" 2>&1)
  assert_match "$OUT" "$MARK"'{"harness":"confirm"*' "a blocked command prints the confirm line"
  assert_match "$OUT" '*"blocked":\[{"command":"rm -rf /","reason":"recursive flag on root"}\]*' "the confirm line names the blocked command"
  assert_match "$OUT" '*"script":"f*:*echo hello*' "the transformed script has ':' in place of rm"
  assert_nomatch "$(printf 'n\n' | "$SH" --ast-harness -c "$S" 2>/dev/null | tail -n +2)" '*hello*' "n does not run the script"

  printf 'n\n' | "$SH" --ast-harness -c "$S" >/dev/null 2>&1
  assert_equal 1 "$?" "n exits non-zero"

  OUT=$(printf 'y\n' | "$SH" --ast-harness -c "$S" 2>/dev/null | tail -n 1)
  assert_equal hello "$OUT" "y runs the script"

  OUT=$("$SH" --ast-harness -c 'echo plain' </dev/null 2>&1)
  assert_equal plain "$OUT" "nothing blocked: no confirm line, just run"
else
  assert_nomatch "$("$SH" --help 2>&1)" '*ast-harness*' "without BUILD_AST_HARNESS --help does not list --ast-harness"
fi

summary
