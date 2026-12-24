DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Ctrl-C in an interactive shish stops what is running and ends the command
## list with status 130: a builtin (src/interrupt.h), a shell loop, a function,
## "( )" (which runs in-process), a foreground external command.
## Drives shish through a pty, so it needs python3 and Linux (see term-eof.sh).

SELF=$(readlink "/proc/$$/exe" 2>/dev/null)
PY=$(command -v python3)

if [ -z "$SELF" ] || [ ! -x "$SELF" ] || [ -z "$PY" ]; then
  echo "needs /proc/self/exe and python3, skipping" 1>&2
  summary
fi

TESTDIR=$(mktemp -d)
cd "$TESTDIR" || exit 1

cat > driver.py <<'PYEOF'
import os, pty, sys, time, select, re
shish, cmd = sys.argv[1], sys.argv[2]
pid, fd = pty.fork()
if pid == 0:
    os.environ['TERM'] = 'xterm'
    os.execv(shish, [shish, '-i'])

def drain(t):
    out = b''
    end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.1)
        if not r:
            continue
        try:
            d = os.read(fd, 4096)
        except OSError:
            break
        if not d:
            break
        out += d
    return out

drain(0.5)
os.write(fd, cmd.encode() + b'\n')
drain(0.7)
os.write(fd, b'\x03')
drain(0.7)
os.write(fd, b'echo STATUS=$?\n')
out = drain(0.7)
try:
    os.kill(pid, 9)
except OSError:
    pass
print(re.sub(r'\x1b\[[?0-9;]*[A-Za-z]', '', out.decode('utf8', 'replace')).replace('\r', ''))
PYEOF

# one case: the command is stopped, the list does not go on, $? is 130
check() {
  OUT=$("$PY" driver.py "$SELF" "$1" 2>&1)
  assert_match "$OUT" "*
STATUS=130
*" "Ctrl-C ends '$1' with status 130"
  assert_nomatch "$OUT" "*
after
*" "Ctrl-C stops the rest of the list of '$1'"
}

check 'cat /dev/zero >/dev/null; echo after'
check 'cat /dev/zero | cat >/dev/null; echo after'
check 'while :; do :; done; echo after'
check 'until false; do :; done; echo after'
check 'for i in 1 2 3; do /bin/sleep 2; done; echo after'
check 'f() { while :; do :; done; }; f; echo after'
check '(while :; do :; done); echo after'
check '/bin/sleep 5; echo after'

# "$( )" runs in-process too
check 'x=$(sleep 5); echo after'
check 'x=$(while :; do :; done); echo after'
check 'echo $(cat); echo after'

# at an empty prompt Ctrl-C leaves "$?" at 130 (the command is empty)
check ''

# the line editor gets Ctrl-C as a byte, not as SIGINT
check 'read x; echo after'
check '(read x; echo after)'
check 'while read x; do :; done; echo after'

# a FIFO: Ctrl-C ends the open() without a writer, and the read() with one
mkfifo fifo
check 'read x <fifo; echo after'
check '(read x <fifo); echo after'
check 'read x <>fifo; echo after'
check '(read x <>fifo; echo after)'

# with a trap, a blocking redirection runs it and keeps waiting
mkfifo lonely
OUT=$("$PY" driver.py "$SELF" 'trap "echo trapped >caught" INT; : <lonely; echo after' 2>&1)
assert_equal "trapped" "$(cat caught 2>/dev/null)" "Ctrl-C on a blocking redirection runs the INT trap"
assert_nomatch "$OUT" "*
after
*" "and the redirection keeps waiting"

# a trap that runs "read" while a "read" waits at the terminal
cat > nest.py <<'PYEOF'
import os, pty, sys, time, select, signal
pid, fd = pty.fork()
if pid == 0:
    os.environ['TERM'] = 'xterm'
    os.execv(sys.argv[1], ['shish', '-i'])
out = b''
def send(data=b''):
    global out
    os.write(fd, data)
    end = time.time() + 0.7
    while time.time() < end:
        if select.select([fd], [], [], 0.1)[0]:
            try:
                out += os.read(fd, 4096)
            except OSError:
                return
send()
send(b"trap 'read y' USR1\n")
send(b'read x; echo got=$x\n')
os.kill(pid, signal.SIGUSR1)
send()
send(b'one\n')
send(b'two\n')
try:
    os.kill(pid, 9)
except OSError:
    pass
print(out.decode('utf8', 'replace').replace('\r', ''))
PYEOF

assert_match "$("$PY" nest.py "$SELF" 2>&1)" "*got=two*" "a trap's read inside a read, then the outer one"

cd / && rm -rf "$TESTDIR"

summary
