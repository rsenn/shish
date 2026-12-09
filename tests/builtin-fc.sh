DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Testing the fc builtin: history only exists in an interactive shell, so each case feeds
## commands to "shish -i" (HOME is a scratch directory with no history file).

[ -n "$SHISH_SELF" ] && [ -x "$SHISH_SELF" ] || { summary; exit; }
case $(type fc 2>/dev/null) in *builtin*) ;; *) summary; exit ;; esac

H=$(mktemp -d)
sess() { rm -f "$H/.history"; printf '%s\n' "$@" | HOME=$H "$SHISH_SELF" -i 2>&1 | sed 's/'"$(printf '\033')"'\[[?0-9;]*[a-zA-Z]//g'; }

assert_equal "$(printf '1\techo a\n2\techo b')" "$(sess 'echo a' 'echo b' 'fc -l' | tail -n +3)" "fc -l lists the previous commands with numbers, not itself"
assert_equal "$(printf '\techo b')" "$(sess 'echo a' 'echo b' 'fc -ln -1' | tail -n 1)" "fc -ln -1 lists the previous command without a number"
assert_equal "$(printf '2\techo b\n1\techo a')" "$(sess 'echo a' 'echo b' 'fc -lr' | tail -n 2)" "fc -lr lists newest first"
assert_equal "$(printf '2\techo b\n1\techo a')" "$(sess 'echo a' 'echo b' 'fc -l 2 1' | tail -n 2)" "fc -l 2 1 lists in reverse"
assert_equal "$(printf '1\techo a\n2\techo b')" "$(sess 'echo a' 'echo b' 'fc -l 1 99' | tail -n 2)" "a last beyond the list is clamped"
assert_equal "$(printf '2\techo b')" "$(sess 'echo a' 'echo b' 'fc -l ech' | tail -n 1)" "a string selects the newest command starting with it"
assert_equal "1" "$(sess 'echo a' 'echo b' 'echo c' 'fc -s b=x -2' | grep -c '^x$')" "fc -s old=new runs the substituted command"
assert_equal "x" "$(sess 'echo a' 'fc -s a=x' | tail -n 1)" "fc -s a=x replaces a in the previous command"
assert_equal "$(printf '1\techo a\n2\techo x\n')" "$(sess 'echo a' 'fc -s a=x' 'fc -l' | tail -n 2)" "the re-executed command, not fc, is entered in the history"
assert_equal "1" "$(sess 'echo a' 'fc -s zz; echo st=$?' | grep -c 'st=1')" "an unknown string is an error"
assert_equal "1" "$(sess 'false' 'fc -s; echo st=$?' | grep -c 'st=1')" "fc -s returns the status of the command it ran"
rm -rf "$H"

summary
