DIR=$(dirname "${0}")
. "$DIR/common.sh"

## vi editing mode (src/term/term_vimode.c): ESC enters command mode.
## Drives an interactive shish through a pty, so it needs python3 and Linux.

SELF=$(readlink "/proc/$$/exe" 2>/dev/null)
PY=$(command -v python3)

if [ -z "$SELF" ] || [ ! -x "$SELF" ] || [ -z "$PY" ]; then
  echo "needs /proc/self/exe and python3, skipping" 1>&2
  summary
fi

TESTDIR=$(mktemp -d)
cd "$TESTDIR" || exit 1

cat > driver.py <<'PYEOF'
import os, pty, sys, select
pid, fd = pty.fork()
if pid == 0:
    os.environ['HOME'] = os.getcwd()
    os.execv(sys.argv[1], ['shish', '-i'])
def rd(t):
    o = b''
    while select.select([fd], [], [], t)[0]:
        try: d = os.read(fd, 4096)
        except OSError: break
        if not d: break
        o += d
    return o
rd(1)
os.write(fd, sys.argv[2].encode().decode('unicode_escape').encode('latin1') + b'\n')
out = rd(0.8).decode(errors='replace').replace('\r', '').split('\n')
print([l for l in out if l and '$' not in l][-1])
os.write(fd, b'exit\n')
PYEOF

vi() { "$PY" driver.py "$SELF" "$1" 2>/dev/null; }

assert_equal "one three" "$(vi 'echo one two three\x1bbbdw')" "bb dw: delete the word under the cursor"
assert_equal "aa bb XX" "$(vi 'echo aa bb cc\x1bbcwXX\x1b')" "cw changes a word and ESC leaves insert mode"
assert_equal "abc" "$(vi 'echo abc\x1bxp')" "x then p puts the deleted character back"
assert_equal "ok" "$(vi 'echo foo bar\x1bddiecho ok')" "dd clears the line"
assert_equal "hello!" "$(vi 'echo hello\x1bA!')" "A appends at the end"
assert_equal "x c" "$(vi 'echo x a.b c\x1b0wwdW')" "dW deletes a whole blank-delimited word"
assert_equal "x .b c" "$(vi 'echo x a.b c\x1b0wwdw')" "dw stops at punctuation"
assert_equal "x a.b" "$(vi 'echo x a.b c\x1b0WWWdW')" "W moves over a.b in one step"
assert_equal "y c" "$(vi 'echo a.b c\x1bBcWy\x1b')" "B and cW change a big word"

## undo, redo, restore, repeat
assert_equal "abc" "$(vi 'echo abc\x1bxu')" "u undoes the x"
assert_equal "ab" "$(vi 'echo abc\x1bxuu')" "a second u redoes it"
assert_equal "abc" "$(vi 'echo abc\x1bxxU')" "U restores the line as it was when command mode began"
assert_equal "abc" "$(vi 'echo abc\x1bAd\x1bu')" "u undoes an insert as a whole"
assert_equal "c d" "$(vi 'echo a b c d\x1b0wdw.')" ". repeats dw"
assert_equal "e f" "$(vi 'echo a b c d e f\x1b0wxx..' | sed 's/^ *//;s/^[a-d] //;s/^[a-d] //')" ". repeats x"

## more edits and counts
assert_equal "ABc" "$(vi 'echo abc\x1b0w2~')" "2~ toggles two characters"
assert_equal "abbb" "$(vi 'echo ab\x1bx3p')" "3p puts the text back three times"
assert_equal "xababab" "$(vi 'echo x\x1b3Aab\x1b')" "3A repeats the typed text"
assert_equal "bcdef" "$(vi 'echo abcdef\x1b6|x')" "6| goes to column 6"
assert_equal "xy" "$(vi 'echo x"(ab)"y\x1b0f(d%')" "d% deletes up to the matching bracket"
assert_equal "foo Z" "$(vi 'echo foo bar\x1bbciwZ\x1b')" "ciw changes the word under the cursor"
assert_equal "foo baz" "$(vi 'echo foo bar baz\x1b0wwdaw')" "daw deletes the word and the blank after it"
assert_equal "Z c" "$(vi 'echo "a b" c\x1b0f"ci"Z\x1b')" 'ci" changes the text inside the quotes'
assert_equal "(Q)" "$(vi 'echo "(x y)"\x1b0f(ci(Q\x1b')" "ci( changes the text inside the brackets"

## insert mode: Ctrl-w and Ctrl-u
assert_equal "one three" "$(vi 'echo one two\x17three')" "Ctrl-w deletes the word before the cursor"
assert_equal "ok" "$(vi 'garbage\x15echo ok')" "Ctrl-u deletes everything before the cursor"

## g_ and ge
assert_equal "Z" "$(vi 'echo ab cd\x1b0wdg_AZ\x1b')" "dg_ deletes up to the last non-blank"
assert_equal "a cd" "$(vi 'echo ab cd\x1b$gex')" "ge goes to the end of the previous word"

## history: / ? n N G #
hist() {
  rm -f "$TESTDIR"/.[a-z]*
  vi "echo alpha\necho beta\necho gamma\n$1"
}

assert_equal "alpha" "$(hist '\x1b/alp\n')" "/pat finds an older line"
assert_equal "beta" "$(hist '\x1b/a\nnn?a\n')" "?pat searches back towards the newest"
assert_equal "alpha" "$(hist '\x1b/a\nnnNn')" "n repeats the search and N reverses it"
assert_equal "beta" "$(hist '\x1b/^echo b\n')" "^ anchors the pattern"
assert_equal "alpha" "$(hist '\x1b/a?p*a\n')" "the pattern is a shell pattern"
assert_equal "alpha" "$(hist '\x1bG')" "G goes to the oldest entry"
assert_equal "beta" "$(hist '\x1b2G')" "2G goes to entry 2"
assert_equal "gamma" "$(hist 'echo no\x1b#\n\x1bkk')" "# enters the line as a comment, running nothing"

## v: the line, or entry n, goes through $VISUAL and then runs
cat >ed.sh <<'EOF'
#!/bin/sh
: >edited.flag
sed 's/echo /echo new-/' "$1" >ed.tmp && cat ed.tmp >"$1"
EOF
chmod +x ed.sh
VISUAL=$TESTDIR/ed.sh
TMPDIR=$TESTDIR
export VISUAL TMPDIR

assert_equal "new-orig" "$(hist 'echo orig\x1bv')" "v runs the edited line"
assert_equal "new-beta" "$(hist '\x1b2v')" "2v edits history entry 2"
rm -f "$TESTDIR"/.[a-z]*
vi 'echo orig\x1bv' >/dev/null
assert_equal "echo orig|echo new-orig" "$(cat "$TESTDIR"/.history | grep -v exit | tr '\n' '|' | sed 's/|$//')" "the edited command is in the history, the fc line is not"

rm -f edited.flag
vi 'echo "a\nb\x1bv\n"' >/dev/null
assert_equal "no" "$(test -f edited.flag && echo yes || echo no)" "v does nothing at a continuation prompt"

VISUAL=false
assert_equal "no" "$(vi 'touch ran\x1bv' >/dev/null; test -f ran && echo yes || echo no)" "a failing editor runs nothing"

cd /
rm -rf "$TESTDIR"
summary
