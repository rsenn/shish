DIR=$(dirname "${0}")
. "$DIR/common.sh"

## floating-point conversions of the printf builtin and of awk's printf /
## OFMT / CONVFMT against gawk (both work on IEEE doubles, so every digit
## has to agree), and against the system printf for the values that a
## double and its long double share. Needs gawk and the printf and awk
## builtins; without them nothing is checked.

have() {
  for _n; do
    case $(type "$_n" 2>/dev/null) in *builtin*) ;; *) return 1 ;; esac
  done
}

if ! command -v gawk >/dev/null 2>&1 || ! have printf awk; then
  echo "printf-awk-parity: skipped (needs gawk, builtin printf and awk)"
  exit 0
fi

vals='1e15 1e30 1e-320 2.25 2.35 -0.0 0 0.1 1.5 123456789.987654321 1e300 5e-324 99999.95 1e23 4.35 -3.14159 +nan -nan +inf -inf'
fmts='%f %e %g %E %G %a %A %.0f %.1f %.20f %.0e %.3g %.0g %12.4f %-12.2e %+f %08.2f %#.0f %#g %#.0e %.50f %.30e %.0a %.3a %#a %.1a'

for f in $fmts; do
  for v in $vals; do
    want=$(gawk "BEGIN { printf \"$f\", \"$v\" + 0 }")
    got=$(awk "BEGIN { printf \"$f\", \"$v\" + 0 }")
    assert_equal "$want" "$got" "awk printf \"$f\" $v"
    ## the builtin printf follows the C library for -0.0 and the specials
    case $v in
      -0.0|*inf|*nan) continue ;;
    esac
    assert_equal "$want" "$(printf "$f" "$v")" "printf '$f' $v"
  done
done

## the system printf reads a long double: compare where that is exact
## (-nan is left out: the sign of a NaN comes from strtod of the C library)
for f in '%f' '%e' '%g' '%a' '%A' '%.1f' '%.20f' '%.3a' '%10.2f' '%+f' '%08.2f' '%5f' '%-8e|'; do
  for v in 1.5 2.25 0.5 2.5 -0.0 0 1024 inf -inf nan; do
    want=$(command printf "$f" "$v")
    got=$(printf "$f" "$v")
    case $f in %a|%A|%.3a) [ "$v" = 0 ] || [ "$v" = -0.0 ] || continue ;; esac  ## x87 hex digits differ
    assert_equal "$want" "$got" "printf '$f' $v equals the system printf"
  done
done

## OFMT / CONVFMT
for o in '%.2f' '%.10g' '%e' '%.30g' '%10.3f' '%#.3g'; do
  for v in 3.14159265358979 0.1 1e-7 123456.789 1e30; do
    prog="BEGIN { OFMT = \"$o\"; CONVFMT = \"$o\"; x = $v; print x; y = x \"\"; print y }"
    assert_equal "$(gawk "$prog")" "$(awk "$prog")" "awk OFMT/CONVFMT $o of $v"
  done
done

## numbers awk prints without a format
for v in 1e30 1e15 -0.0 +inf -inf 100 0.1 1e300; do
  prog="BEGIN { x = \"$v\" + 0; print x; print x \"\" }"
  assert_equal "$(gawk "$prog")" "$(awk "$prog")" "awk print $v"
done

summary
