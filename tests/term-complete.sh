DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Tab-completion of the first word of a command: reserved words that
## begin a construct, builtins and defined functions (src/term/term_complete.c).
## Drives an interactive shish through a pty, so it needs python3 and Linux.

SELF=$(readlink "/proc/$$/exe" 2>/dev/null)
PY=$(command -v python3)

if [ -z "$SELF" ] || [ ! -x "$SELF" ] || [ -z "$PY" ]; then
  echo "needs /proc/self/exe and python3, skipping" 1>&2
  summary
fi

TESTDIR=$(mktemp -d)
cd "$TESTDIR" || exit 1
: > zzfile
: > cf_alpha.txt
: > cf_beta
: > .cf_hidden
: > cfx1
: > 'qw file'
: > "qs'file"
: > cfx2
mkdir cf_dir
: > cf_dir/inner_file
ln -s cf_dir cf_link

cat > driver.py <<'PYEOF'
import os, pty, sys, time, select, re, fcntl, termios, struct
shish = sys.argv[1]
chunks = [c.encode().decode('unicode_escape').encode('latin1') for c in sys.argv[2:]]
pid, fd = pty.fork()
if pid == 0:
    os.environ['TERM'] = 'xterm'
    os.environ['PATH'] = '/usr/bin:/bin'  # the command word also completes from PATH
    os.execv(shish, [shish, '-i'])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
out = b''
def drain(t):
    global out
    end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            try: d = os.read(fd, 4096)
            except OSError: return
            if not d: return
            out += d
drain(1.0)
for c in chunks:
    os.write(fd, c); drain(0.4)
os.write(fd, b'exit\n'); drain(0.4)
txt = re.sub(r'\x1b\[[?0-9;]*[A-Za-z]', '', out.decode('utf8', 'replace')).replace('\r', '')
print(txt)
PYEOF

## complete <chunk>...   feed each chunk to the editor, print the screen
complete() {
  "$PY" driver.py "$SELF" "$@" 2>&1
}

OUT=$(complete 'ech' '\t' 'hi\n')
assert_match "$OUT" "*echo hi*" "a unique builtin prefix completes at the first word (ech<TAB> -> echo )"

OUT=$(complete 'cas' '\t' '\x03')
assert_match "$OUT" "*case *" "a construct keyword completes (cas<TAB> -> case )"

OUT=$(complete 'unti' '\t' '\x03')
assert_match "$OUT" "*until *" "unti<TAB> -> until"

OUT=$(complete 'myfunc() { echo called; }\n' 'myfu' '\t' '\n')
assert_match "$OUT" "*myfunc *called*" "a defined function name completes and runs"

OUT=$(complete 'echo a; ech' '\t' 'b\n')
assert_match "$OUT" "*echo a; echo b*" "the word after ';' is a command position"

OUT=$(complete 'if ech' '\t' 'c; then echo t; fi\n')
assert_match "$OUT" "*if echo c; then*" "the word after 'if' is a command position"

OUT=$(complete 'echo ech' '\t' '\x03')
assert_nomatch "$OUT" "*echo echo*" "the second word does not complete to a builtin"

OUT=$(complete '\t' '\t' '\x03')
assert_nomatch "$OUT" "*while*" "a bare TAB does not list keywords and builtins"
assert_match "$OUT" "*zzfile*" "a bare TAB still lists the files"

OUT=$(complete 'esa' '\t' '\x03')
assert_match "$OUT" "*esac *" "esa<TAB> -> esac"

OUT=$(complete 'don' '\t' '\x03')
assert_match "$OUT" "*done *" "don<TAB> -> done"

## file names: a unique file gets a space, a directory (or a link to one) a slash
OUT=$(complete 'echo cf_al' '\t' '\n')
assert_match "$OUT" "*echo cf_alpha.txt *cf_alpha.txt*" "a unique file name completes with a trailing space"

OUT=$(complete 'echo cf_di' '\t' 'x\n')
assert_match "$OUT" "*echo cf_dir/x*" "a unique directory completes with a trailing slash"

OUT=$(complete 'echo cf_li' '\t' 'x\n')
assert_match "$OUT" "*echo cf_link/x*" "a symlink to a directory completes with a slash too"

OUT=$(complete 'echo cf_dir/in' '\t' '\n')
assert_match "$OUT" "*echo cf_dir/inner_file *" "completion looks inside the directory typed so far"

OUT=$(complete 'echo cfx' '\t' '\x03')
assert_match "$OUT" "*cfx1*cfx2*" "several candidates are listed"
assert_nomatch "$OUT" "*cfx1 *echo cfx1*" "and nothing is inserted beyond what they share"

OUT=$(complete 'echo ' '\t' '\x03')
assert_nomatch "$OUT" "*.cf_hidden*" "dotfiles are not offered for a bare TAB"
assert_match "$OUT" "*cf_beta*" "ordinary files are"

OUT=$(complete 'echo .cf_' '\t' '\n')
assert_match "$OUT" "*echo .cf_hidden *" "dotfiles are offered once a leading dot is typed"

OUT=$(complete 'echo .' '\t' '\x03')
assert_match "$OUT" "*.cf_hidden*" "a bare dot lists the dotfiles"
assert_match "$OUT" "* ../ *" "and .. (which readdir would give)"

OUT=$(complete 'echo "qw fi' '\t' '\n')
assert_match "$OUT" '*echo "qw file" *qw file*' "a word inside double quotes completes and closes the quote"

OUT=$(complete 'echo qw\\ fi' '\t' '\n')
assert_match "$OUT" '*echo qw\\ file *qw file*' "a backslash-escaped blank completes"

OUT=$(complete 'echo qw' '\t' '\n')
assert_match "$OUT" '*echo qw\\ file *qw file*' "inserted blanks are backslash-escaped"

OUT=$(complete "echo 'qs" '\t' '\n')
assert_match "$OUT" "*echo 'qs'\\\\''file' *qs'file*" "a quote inside single quotes is written as '\\''"

## $VAR/ and ${VAR}/ are expanded to look the directory up; the line keeps them
OUT=$(complete 'd=cf_dir\n' 'echo $d/in' '\t' '\n')
assert_match "$OUT" '*echo $d/inner_file *cf_dir/inner_file*' "a path under \$VAR completes"

OUT=$(complete 'd=cf_dir\n' 'echo "${d}/in' '\t' '\n')
assert_match "$OUT" '*echo "${d}/inner_file" *' "and under \${VAR} inside quotes"

OUT=$(complete 'd=cf_dir\n' "echo '\$d/in" '\t' '\x03')
assert_nomatch "$OUT" '*inner_file*' "a single-quoted \$ is a literal one"

OUT=$(complete 'echo $nosuch_var/cf_al' '\t' '\x03')
assert_nomatch "$OUT" '*cf_alpha.txt*' "an unset variable offers nothing"

## a long list is asked about first
mkdir many
i=100
while [ $i -lt 230 ]; do
  : >many/f$i
  i=$((i + 1))
done

OUT=$(complete 'echo many/f' '\t' 'n' 'done\n')
assert_match "$OUT" '*Display all 130 possibilities?*' "more than 100 candidates are asked about"
assert_nomatch "$OUT" '*f105  *' "n shows none of them"
assert_match "$OUT" '*echo many/fdone*' "and the line is as it was"

OUT=$(complete 'echo many/f' '\t' 'y' '\x03')
assert_match "$OUT" '*f105  *' "y lists them"

## redirection targets, the listing, and when it is shown
OUT=$(complete 'echo x >cf_al' '\t' '\n' 'echo ok\n')
assert_match "$OUT" '*echo x >cf_alpha.txt *' "a redirection target completes without a blank"

OUT=$(complete 'cd . >cf_al' '\t' '\x03')
assert_match "$OUT" '*cd . >cf_alpha.txt *' "a redirection after cd takes a file"

OUT=$(complete 'echo >ech' '\t' '\x03')
assert_nomatch "$OUT" '*>echo*' "a redirection target is not a command"

OUT=$(complete 'echo cf_' '\t' '\x03')
assert_match "$OUT" '*cf_dir/ *' "directories are listed with a slash"

OUT=$(complete 'echo cf_al' '\t' '\x03')
assert_nomatch "$OUT" '*possibilities*' "a unique match asks nothing"

: >lst_same_a
: >lst_same_b
OUT=$(complete 'echo lst' '\t' '\x03')
assert_match "$OUT" '*echo lst_same_*' "TAB adds what the candidates share"
assert_nomatch "$OUT" '*lst_same_a*' "and shows no list then"

## what is inserted reads back as the file name, whatever it holds: unquoted, "..." and '...'
specials=' '"'"'"\$`*?[]();&|<>~!#{}'
chunks() {
  i=0
  rest=$specials
  while [ -n "$rest" ]; do
    i=$((i + 1))
    rest=${rest#?}
    printf '%s\n' "printf \"<%s>\\\\n\" $1x$i/q" '\t' '\n'
  done
}
rest=$specials
i=0
while [ -n "$rest" ]; do
  i=$((i + 1))
  ch=${rest%"${rest#?}"}
  rest=${rest#?}
  mkdir "x$i"
  : >"x$i/q${ch}z"
done

for q in '' '"' "'"; do
  OUT=$(
    IFS='
'
    set -f
    complete $(chunks "$q")
  )
  rest=$specials
  i=0
  bad=
  while [ -n "$rest" ]; do
    i=$((i + 1))
    ch=${rest%"${rest#?}"}
    rest=${rest#?}
    printf '%s\n' "$OUT" | grep -q -F "<x$i/q${ch}z>" || bad="$bad$ch"
  done
  assert_equal "" "$bad" "completed names read back (quote: ${q:-none})"
done

mkdir ctl
: >"ctl/zq
echo pwned"
OUT=$(complete 'echo ctl/zq' '\t' '\n')
assert_nomatch "$OUT" '*pwned*' "a name with a newline is not offered"

mkdir til
: >'til/~t'
OUT=$(complete 'cd til\n' 'printf "<%s>\\n" ' '\t' '\n')
assert_match "$OUT" '*<~t>*' "an inserted leading ~ is escaped"

OUT=$(complete 'echo "$HOM' '\t' '\x03')
assert_match "$OUT" '*echo "$HOME" *' "a variable completed in quotes closes them"

OUT=$(complete '"ech' '\t' '\x03')
assert_match "$OUT" '*"echo" *' "and so does a command word"

mkdir -p sig/TERM && OUT=$(complete 'cd sig\n' 'trap : TE' '\t' '\x03')
assert_match "$OUT" '*trap : TERM *' "a signal name is not taken for a directory"
## values after NAME=, command names after "command"/"type", aliases for unalias
OUT=$(complete 'v=cf_al' '\t' '; echo "<$v>"\n')
assert_match "$OUT" '*<cf_alpha.txt>*' "the value of an assignment completes"

OUT=$(complete 'export v=cf_al' '\t' '\x03')
assert_match "$OUT" '*export v=cf_alpha.txt *' "also behind export"

OUT=$(complete 'command ech' '\t' '\x03')
assert_match "$OUT" '*command echo *' "a command name after command"

OUT=$(complete 'type unti' '\t' '\x03')
assert_match "$OUT" '*type until *' "and after type"

OUT=$(complete 'alias zzalias=ls\n' 'unalias zza' '\t' '\x03')
assert_match "$OUT" '*unalias zzalias *' "unalias completes alias names"

## $PATH commands, directories for cd, variable names, the "in" of a for
mkdir bin
printf '#!/bin/sh\necho pathcmd-ran\n' > bin/zzqexec_cmd
chmod +x bin/zzqexec_cmd

OUT=$(complete "PATH=$TESTDIR/bin:\$PATH\n" 'zzqex' '\t' '\n')
assert_match "$OUT" "*zzqexec_cmd *pathcmd-ran*" "a command word completes from \$PATH"

OUT=$(complete 'cd cf_' '\t' '\x03')
assert_match "$OUT" "*cf_dir*cf_link*" "cd offers directories (and links to them)"
assert_nomatch "$OUT" "*cf_alpha*" "cd does not offer plain files"

OUT=$(complete 'echo $HOM' '\t' '\x03')
assert_match "$OUT" '*echo $HOME *' 'a $NAME completes from the variables'

OUT=$(complete 'echo ${HOM' '\t' '\x03')
assert_match "$OUT" '*echo ${HOME} *' 'a ${NAME completes and closes the brace'

OUT=$(complete 'for x i' '\t' '\x03')
assert_match "$OUT" '*for x in *' "the word after for NAME completes to in"

OUT=$(complete 'unset HOM' '\t' '\x03')
assert_match "$OUT" '*unset HOME *' "unset completes variable names"

## signals after kill - and trap, jobs after %
OUT=$(complete 'kill -HU' '\t' '\x03')
assert_match "$OUT" '*kill -HUP *' "kill -HU completes to -HUP"

OUT=$(complete 'trap : TER' '\t' '\x03')
assert_match "$OUT" '*trap : TERM *' "the signal after a trap action completes"

OUT=$(complete 'sleep 3 &\n' 'kill %' '\t' '\x03')
assert_match "$OUT" '*kill %1 *' "% completes to the job ids"

cd / && rm -rf "$TESTDIR"

summary
