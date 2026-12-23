DIR=$(dirname "${0}")
. "$DIR/common.sh"

## mkfifo builtin (src/builtin/core/builtin_mkfifo.c); skipped when mkfifo is external
case $(type mkfifo) in
*builtin*) ;;
*) echo "mkfifo is not a builtin, skipping" 1>&2; summary ;;
esac

T=$(mktemp -d)
cd "$T" || exit 1

mkfifo p
assert_equal "0 0" "$? $(test -p p; echo $?)" "mkfifo creates a FIFO"

mkfifo -m 600 q
assert_equal "prw-------" "$(ls -l q | cut -c1-10)" "-m 600 sets the mode"

mkfifo --mode=g=r,o= r
assert_equal "prw-r-----" "$(ls -l r | cut -c1-10)" "symbolic mode"

mkfifo p 2>/dev/null
assert_equal "1" "$?" "an existing name fails"

mkfifo a b 2>/dev/null
assert_equal "0 0 0" "$? $(test -p a; echo $?) $(test -p b; echo $?)" "several operands"

mkfifo 2>/dev/null
assert_equal "1" "$?" "missing operand fails"

mkfifo -m zz x 2>/dev/null
assert_equal "1 1" "$? $(test -e x; echo $?)" "invalid mode creates nothing"

cd /
rm -rf "$T"
summary
