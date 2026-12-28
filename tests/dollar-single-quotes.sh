#!/bin/sh
# POSIX.1-2024 XCU 2.2.4 Dollar-Single-Quotes.
#
# Each case runs in a child shell, so one parse failure cannot abort the file.
# Results are compared as hex bytes. SH=<shell> tests another shell.
. "$(dirname "$0")/common.sh"

SH=${SH:-$(readlink "/proc/$$/exe")}
export LC_ALL=C

hex() {
  od -An -v -tx1 | tr -d ' \n'
}

# run the script $1, print its stdout as hex
run() {
  "$SH" -c "$1" 2>/dev/null | hex
}

# the word $1 expands to exactly one field with the bytes $2
check() {
  assert_equal "<$2>" "<$(run "set -- $1; test \$# = 1 && printf %s \"\$1\"")>" "$3"
}

# the word $1 expands to exactly the text $2
text() {
  check "$1" "$(printf %s "$2" | hex)" "$3"
}

## literal preservation
text "\$''" '' "empty \$'' is one empty field"
text "\$'abc'" 'abc' "regular characters are preserved"
text "\$'a b  c'" 'a b  c' "blanks are preserved, no field splitting"
check "\$'a	b'" 610962 "literal tab is preserved"
check "\$'a
b'" 610a62 "literal newline is preserved"
text "\$'\$HOME \${x} \$(echo n) \$((1+1))'" '$HOME ${x} $(echo n) $((1+1))' "no expansion inside"
text "\$'\`echo n\`'" '`echo n`' "backquotes are literal"
text "\$'* ? [a] ~'" '* ? [a] ~' "no pathname or tilde expansion"
text "\$'; | & < > ( ) #'" '; | & < > ( ) #' "operators and # are literal"
text "\$'\"'" '"' "unescaped double-quote is literal"
check "\$'$(printf '\303\244')'" c3a4 "non-ASCII bytes are preserved"

## single-character escapes
check "\$'\\\"'" 22 '\" is a double-quote'
check "\$'\\''" 27 "\\' is a single-quote"
check "\$'\\\\'" 5c '\\ is a backslash'
check "\$'\\a'" 07 '\a is alert'
check "\$'\\b'" 08 '\b is backspace'
check "\$'\\e'" 1b '\e is ESC'
check "\$'\\f'" 0c '\f is form-feed'
check "\$'\\n'" 0a '\n is newline'
check "\$'\\r'" 0d '\r is carriage-return'
check "\$'\\t'" 09 '\t is tab'
check "\$'\\v'" 0b '\v is vertical-tab'
check "\$'x\\n'" 780a "a trailing newline is part of the word"

## an escaped quote does not terminate the sequence
check "\$'a\\'b'" 612762 "\\' in the middle does not terminate"
check "\$'\\'\\''" 2727 "two escaped quotes"
check "\$'a\\\\'" 615c "a quote after \\\\ does terminate"
check "\$'a\\\\\\'b'" 615c2762 "\\\\ followed by \\'"
check "\$'\\x27;b'" 273b62 '\x27 does not terminate'
check "\$'\\047;b'" 273b62 '\047 does not terminate'
check "\$'\\c\\\\'x" 1c78 "a quote after \\c\\\\ terminates"

## \cX: the ^c column of the stty control character table
n=1
for c in A B C D E F G H I J K L M N O P Q R S T U V W X Y Z; do
  l=$(printf %s "$c" | tr 'A-Z' 'a-z')
  h=$(printf %02x "$n")
  check "\$'\\c$c'" "$h" "\\c$c is 0x$h"
  check "\$'\\c$l'" "$h" "\\c$l is 0x$h"
  n=$((n + 1))
done

check "\$'\\c['" 1b '\c[ is ESC'
check "\$'\\c\\\\'" 1c '\c\\ is FS'
check "\$'\\c]'" 1d '\c] is GS'
check "\$'\\c^'" 1e '\c^ is RS'
check "\$'\\c_'" 1f '\c_ is US'
check "\$'\\c?'" 7f '\c? is DEL'
check "\$'\\cAB'" 0142 '\cX takes exactly one character'

## \xXX
check "\$'\\x41'" 41 '\x41'
check "\$'\\x7'" 07 'one hex digit'
check "\$'\\x4a\\x4A'" 4a4a 'hex digits of either case'
check "\$'\\x80\\xff'" 80ff 'bytes above 0x7f'
check "\$'\\x7g'" 0767 'a non-hex character ends \x'
check "\$'\\x41 1'" 412031 'a blank ends \x'
check "\$'\\x4\\x31'" 0431 'a backslash ends \x'

## \ddd
check "\$'\\7'" 07 'one octal digit'
check "\$'\\41'" 21 'two octal digits'
check "\$'\\101'" 41 'three octal digits'
check "\$'\\377'" ff 'largest byte'
check "\$'\\1011'" 4131 'at most three octal digits'
check "\$'\\0101'" 0831 'a leading 0 counts as one of the three digits'
check "\$'\\18'" 0138 '8 ends an octal escape'
check "\$'\\7a'" 0761 'a letter ends an octal escape'
check "\$'\\1\\2'" 0102 'consecutive octal escapes'

## processed before word expansion: the result is quoted text
text "\$'\\x24HOME'" '$HOME' "an escaped \$ does not expand"
text "\$'\\044(echo n)'" '$(echo n)' "an escaped \$( does not substitute"
text "\$'\\x2a'" '*' "an escaped * does not glob"
text "\$'\\x7eroot'" '~root' "an escaped ~ does not expand"
text "\$'a\\x20b'" 'a b' "an escaped space does not split"
assert_equal "<$(printf 'a b' | hex)>" "<$(run "IFS=:; set -- \$'a b'; printf %s \"\$1\"")>" \
  "not split with another IFS"
assert_equal "<$(printf 'a:b' | hex)>" "<$(run "IFS=:; set -- \$'a:b'; printf %s \"\$*\"")>" \
  "an IFS character inside is not split"

## position in a word and in other constructs
text "a\$'b'c" 'abc' "joins with unquoted text"
text "\$'a'\$'b'" 'ab' "two sequences join"
text "'a'\$'b'\"c\"" 'abc' "joins with other quoting"
assert_equal "<610a62>" "<$(run "v=\$'a\\nb'; printf %s \"\$v\"")>" "in an assignment"
assert_equal "<0a>" "<$(run "printf %s \${u-\$'\\n'}")>" "in an unquoted \${u-word}"
assert_equal "<796573>" "<$(run "case 'a*' in \$'a*') printf yes;; esac")>" \
  "as a case pattern it matches itself"
assert_equal "<6e6f>" "<$(run "case abc in \$'a*') printf yes;; *) printf no;; esac")>" \
  "as a case pattern * is literal"
assert_equal "<6e>" "<$(run "v=abc; case \${v#\$'*'} in abc) printf n;; esac")>" \
  "in a \${v#word} pattern * is literal"
assert_equal "<610962>" "<$(run "x=\$(printf %s \$'a\\tb'); printf %s \"\$x\"")>" \
  "inside \$(...)"
assert_equal "<22>" "<$(run "printf %s \"\$(printf %s \$'\\\"')\"")>" \
  "inside \$(...) inside double quotes"
assert_equal "<61>" "<$(run "printf %s \$\\
'a'")>" "a line continuation between \$ and ' is removed first"

## negatives: not a dollar-single-quotes sequence
text "\"\$'\\x41'\"" "\$'\\x41'" "literal inside double quotes"
text "'\$'\\n" '$n' "a single-quoted \$ does not start one"
text "\\\$'\\n'" '$\n' "an escaped \$ does not start one"
text "\"\$\"'\\n'" '$\n' "a double-quoted \$ does not start one"
assert_equal "<$(printf "\$'\\\\n'\n" | hex)>" "<$(run "cat <<E
\$'\\n'
E")>" "literal in a here-document"
assert_equal "<$(printf '$ x' | hex)>" "<$(run "printf '%s %s' \$ 'x'")>" \
  "a blank between \$ and ' keeps them apart"
assert_equal "<$(printf '$x' | hex)>" "<$(run "d=\\\$; x='\$'; printf %s \"\${d}\"'x'")>" \
  "an expanded \$ does not start one"

## negatives: unterminated sequences are syntax errors
error() {
  "$SH" -c "$1" >/dev/null 2>&1
  r=$?
  assert_greater "$r" 0 "$2"
}

error "echo \$'abc" "unterminated \$' fails"
error "echo \$'abc\\'" "\\' does not terminate, so it fails"
error "echo \$'" "a lone \$' fails"
error "echo \$'abc\\" "a trailing backslash fails"

## unspecified behaviour: only the surroundings are checked
# a NUL is either kept (the shell cannot, so it vanishes) or ends the sequence
for w in "\$'a\\x00b'c" "\$'a\\0b'c" "\$'a\\x00\\'b'c"; do
  r=$(run "printf %s $w")
  case $r in
    6163 | 616263 | 61006263 | 61276263 | 6100276263) report "NUL in $w" 0 ;;
    *) report "NUL in $w (got $r)" 1 ;;
  esac
done

# the sequence still ends at its closing quote
for w in "\\q" "\\
" "\\x414" "\\777" "\\x" "\\c1"; do
  r=$(run "printf %s \$'$w'; printf Z")
  assert_match "$r" "*5a" "unspecified \$'$w' does not swallow what follows"
done

summary
