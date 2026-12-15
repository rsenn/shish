DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Testing read builtin

TMPFILE=$(mktemp)

## basic single-word read
printf 'hello\n' >"$TMPFILE"
read -r WORD <"$TMPFILE"
assert_equal "hello" "$WORD" "read must capture a single-word line"

## field splitting across multiple variables, remainder goes to the last one
printf 'dev mnt type opt1,opt2 extra field\n' >"$TMPFILE"
read -r DEV MNT TYPE OPTS REST <"$TMPFILE"
assert_equal "dev" "$DEV" "read splits into the 1st variable"
assert_equal "mnt" "$MNT" "read splits into the 2nd variable"
assert_equal "type" "$TYPE" "read splits into the 3rd variable"
assert_equal "opt1,opt2" "$OPTS" "read splits into the 4th variable"
assert_equal "extra field" "$REST" "read puts every remaining field into the last variable"

## -r (raw) must not interpret backslash escapes
printf 'line with \\\\n backslash\n' >"$TMPFILE"
read -r RAWLINE <"$TMPFILE"
assert_equal 'line with \\n backslash' "$RAWLINE" "read -r must leave backslashes untouched"

## -n N reads at most N characters, ignoring further input
printf 'ABCDEFGHIJKLMNOPQRSTUVWXYZ\n' >"$TMPFILE"
read -r -n 10 PARTIAL <"$TMPFILE"
assert_equal "ABCDEFGHIJ" "$PARTIAL" "read -n N must stop after N characters"

## -d sets a custom delimiter instead of newline
printf 'first;second;third' >"$TMPFILE"
read -r -d ';' FIRST <"$TMPFILE"
assert_equal "first" "$FIRST" "read -d must split on the given delimiter instead of newline"

## reading two separate lines in sequence from the same fd
printf 'one\ntwo\n' >"$TMPFILE"
exec 9<"$TMPFILE"
read -r -u 9 LINE1
read -r -u 9 LINE2
exec 9<&-
assert_equal "one" "$LINE1" "read -u must read the 1st line from the given fd"
assert_equal "two" "$LINE2" "read -u must read the 2nd line from the same fd on the next call"

## -S OFFSET: N/+N/-N relative, @N from the start, ^N from the end
printf 'abcde\nsecond\n' >"$TMPFILE"
read -r -S 3 X <"$TMPFILE"
assert_equal "de" "$X" "read -S 3 skips three bytes"
read -r -S +3 X <"$TMPFILE"
assert_equal "de" "$X" "read -S +3 is the same as 3"
read -r -S @6 X <"$TMPFILE"
assert_equal "second" "$X" "read -S @6 seeks to the absolute offset"
read -r -S ^7 X <"$TMPFILE"
assert_equal "second" "$X" "read -S ^7 seeks 7 bytes before the end"
read -r -S ^0 X <"$TMPFILE"; R=$?
assert_equal "1" "$R" "read -S ^0 is at EOF: status 1"
read -r -S @100 X <"$TMPFILE"; R=$?
assert_equal "1" "$R" "read -S past EOF reads nothing: status 1"
exec 9<"$TMPFILE"
read -r -S @6 -u 9 X
assert_equal "second" "$X" "read -S with -u seeks that fd"
read -r -S @0 -u 9 X
assert_equal "abcde" "$X" "read -S @0 rewinds"
read -r -S -6 -u 9 X
assert_equal "abcde" "$X" "read -S -N goes back from the current position"
read -r -S 0 -u 9 X
assert_equal "second" "$X" "two read -S in a row: the buffer is discarded between them"
exec 9<&-
for BAD in @-1 ^-1 @ ^ x '' +; do
  read -r -S "$BAD" X <"$TMPFILE" 2>/dev/null; R=$?
  assert_equal "2" "$R" "read -S '$BAD' is a usage error"
done
echo hi | { read -r -S 1 X 2>/dev/null; R=$?; }
assert_equal "2" "$R" "read -S on a pipe fails with status 2"

## -T VAR: the offset where the next read starts, reads nothing
read -T P <"$TMPFILE"
assert_equal "0" "$P" "read -T on a fresh fd is 0"
exec 9<"$TMPFILE"
read -r -u 9 X
read -T P -u 9
assert_equal "6" "$P" "read -T after one line is the offset of the next line (not the read-ahead end)"
read -r -S @3 -u 9 X
read -T P -u 9
assert_equal "6" "$P" "read -T after -S @3 and a read of 'de' is 6"
read -r -S @2 -u 9 X
read -T P -u 9
assert_equal "6" "$P" "read -T after -S @2 and a line is 6"
exec 9<&-
exec 9<"$TMPFILE"
read -S 5 -T P -u 9 2>/dev/null; R=$?
assert_equal "2" "$R" "read -S with -T is a usage error"
read -n 1 -T P -u 9 2>/dev/null; R=$?
assert_equal "2" "$R" "read -T with -n is a usage error"
read -T P -u 9 X 2>/dev/null; R=$?
assert_equal "2" "$R" "read -T with an operand is a usage error"
exec 9<&-
echo hi | { read -T P 2>/dev/null; R=$?; }
assert_equal "2" "$R" "read -T on a pipe fails with status 2"

rm -f "$TMPFILE"

summary
