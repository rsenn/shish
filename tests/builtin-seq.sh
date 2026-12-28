#!/bin/sh
# seq -f: one %a/%e/%f/%g directive, as in coreutils
. "$(dirname "$0")/common.sh"

# skipped when built without the seq builtin
if test "$(type seq 2>/dev/null)" != "seq is a shell builtin"; then
  summary
  exit 0
fi

line() { seq "$@" 2>&1 | tr '\n' ,; }

assert_equal "01,02,03," "$(line -f %02g 3)" "zero-padded %g"
assert_equal "n1,n2," "$(line -fn%g 2)" "an attached format with a prefix"
assert_equal "%1.0%,%2.0%," "$(line -f '%%%.1f%%' 2)" "%% is a percent sign, precision applies"
assert_equal "[1   ],[2   ]," "$(line -f '[%-4g]' 2)" "left aligned"
assert_equal "[  +1]," "$(line -f '[%+4g]' 1)" "sign and width"
assert_equal "-001,0000,0001," "$(line -f %04g -1 1)" "zeros go after the sign"
assert_equal "1.00e+00," "$(line -f %.2e 1)" "%e"
assert_equal "1.00000,1E+06," "$(line -f %#g 1)$(line -f %G 1000000 1000000)" "'#' keeps zeros, %G"
assert_equal "1:2" "$(seq -s : -f %g 2)" "-s with -f"

for f in a %d %g%g % %.999f; do
  assert_match "$(seq -f "$f" 2 2>&1; echo rc=$?)" '*seq: *rc=1' "format '$f' is rejected"
done

assert_match "$(seq -w -f %g 2 2>&1; echo rc=$?)" '*-w*rc=1' "-f with -w is rejected"
assert_match "$(seq -f 2>&1; echo rc=$?)" '*requires an argument*rc=1' "-f needs an argument"

summary
