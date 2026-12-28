#!/bin/sh
# ${v/pat/rep}, ${v//pat/rep}, ${v/#pat/rep}, ${v/%pat/rep}

. "$(dirname "$0")/common.sh"

# built with ENABLE_PARAM_REPLACE=OFF; shish parses command by command, so nothing below is read
if ! (eval 'v=a; : ${v/a/b}') 2>/dev/null; then
  summary
fi

x='hello world foo'
p=a/b/c
s='a*b?c[d]'
e=

assert_equal 'helloworld foo' "${x/" "/""}" "/ removes the first match"
assert_equal 'helloworldfoo' "${x//" "/""}" "// removes every match"
assert_equal 'hell0 world foo' "${x/o/0}" "/ replaces the first match"
assert_equal 'hell0 w0rld f00' "${x//o/0}" "// replaces every match"
assert_equal 'hell wrld f' "${x//o}" "no replacement deletes"
assert_equal "$x" "${x//}" "an empty pattern matches nothing"

assert_equal 'HELlo world foo' "${x/#hel/HEL}" "/# matches at the start"
assert_equal 'hello world FOO' "${x/%foo/FOO}" "/% matches at the end"
assert_equal "$x $x" "${x/#foo/no} ${x/%hel/no}" "an anchored pattern elsewhere does not match"
assert_equal "+$x" "${x/#/+}" "an empty anchored pattern inserts"

assert_equal 'he_' "${x//l*o/_}" "a match is the longest one"
assert_equal '_world foo' "${x/*o /_}" "* takes all it can"
assert_equal 'he... w.r.d f..' "${x//[lo]/.}" "bracket expression"
assert_equal '-' "${x//*/-}" "* matches the whole value once"
assert_equal '[-][-][]' "[${e/*/-}][${e//*/-}][${e//x/-}]" "* matches an empty value"

assert_equal 'a-b-c' "${p////-}" "// takes a leading / as the pattern"
assert_equal 'a-b/c' "${p/\//-}" "an escaped / in the pattern"
assert_equal 'c/c' "${p/a\/b/c}" "an escaped / inside the pattern"
assert_equal 'a.b.c' "${p//"/"/.}" "a quoted / in the pattern"
assert_equal 'a/x/y/c' "${p/b/x/y}" "a later / belongs to the replacement"

assert_equal 'axb?c[d]' "${s//\*/x}" "an escaped * is literal"
assert_equal 'a*bxc[d]' "${s//'?'/x}" "a quoted ? is literal"
pat='o*'
assert_equal 'hell_' "${x/$pat/_}" "an unquoted \$pat is a pattern"
assert_equal "$x" "${x/"$pat"/_}" "a quoted \$pat is literal"
assert_equal 'hell} world foo' "${x/o/\}}" "an escaped } in the replacement"

unset u
assert_equal '' "${u/a/b}" "an unset parameter stays empty"
set -- aa ba
assert_equal 'xa bx' "$(echo "${@/a/x}")" "\$@ replaces in each parameter"

summary
