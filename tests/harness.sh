#!/bin/sh
## harness mode: "shish --harness SETUP [--control SOCKET]" (BUILD_AST_HARNESS builds only)
. "$(dirname "$0")/common.sh"

SH=$(readlink "/proc/$$/exe" 2>/dev/null)
W=${TMPDIR:-/tmp}/harness.$$
mkdir -p "$W"

cat >"$W/setup" <<'END'
command_resolve() {
  case $1 in
    rm) echo "denied" >&2; return 126 ;;
    greet) REPLY=my_greet ;;
    type) echo "$2 is /usr/bin/$2" ;;
    *) REPLY=$1 ;;
  esac
}
my_greet() { echo "hello $1"; }
END

run() {
  echo x >"$W/keep"
  "$SH" --harness "$W/setup" -c "cd '$W'; $1" 2>/dev/null
}

if "$SH" --harness "$W/setup" -c : 2>/dev/null; then
  assert_equal "hello world" "$(run 'greet world')" "a harness function appears as a command"
  assert_equal "ls is /usr/bin/ls" "$(run 'type ls')" "the hook answers for type"
  assert_nomatch "$(run 'my_greet x; command_resolve a; echo done' )" "*hello*" "the script cannot call a harness function by its name"

  for script in 'rm keep' 'unset -f command_resolve; rm keep' 'echo() { rm keep; }; echo' \
    'command rm keep' 'exec rm keep' 'env rm keep' 'echo keep | xargs rm' 'echo a | rm keep | cat' \
    'trap "rm keep" EXIT' 'x=$(rm keep)' 'eval "rm keep" & wait' 'find . -name keep -exec rm {} \;'; do
    run "$script" >/dev/null
    assert_equal x "$(cat "$W/keep" 2>/dev/null)" "the hook also sees: $script"
  done

  assert_match "$("$SH" --harness "$W/setup" -c 'nosuch' 2>&1)" "*nosuch: not found*" "an unknown command handed back is not found"
  assert_equal "3 b" "$(run 'f() { return 3; }; f; s=$?; set -- a b; shift; echo $s $1')" "special builtins handed back act on the script"
  assert_equal "[]" "$(run 'true; echo "[$REPLY]"')" "REPLY of the hook does not reach the script"

  JS=$(command -v node || command -v bun)

  if [ -n "$JS" ]; then
    cat >"$W/ctl.mjs" <<'END'
import net from 'net';
import { spawn } from 'child_process';

const [sh, setup, sock, script, ...messages] = process.argv.slice(2);
const shish = spawn(sh, ['--harness', setup, '--control', sock, '-c', script], { stdio: ['ignore', 'inherit', 'ignore'] });
let talk = '';
const connect = () => {
  const c = net.connect(sock);
  c.on('error', () => setTimeout(connect, 20));
  c.on('data', d => (talk += d));
  c.on('connect', () => c.write(messages.map(m => m + '\n\n').join('') + '\n'));
};
connect();
shish.on('close', () => {
  process.stdout.write(talk.replace(/harness> /g, ''));
  process.exit(0);
});
END
    assert_equal "5 2
ok
ok
ok
id: not allowed at the harness prompt
error
rm: not allowed at the harness prompt
error
:: not allowed at the harness prompt
error
error
ok" "$("$JS" "$W/ctl.mjs" "$SH" "$W/setup" "$W/sock" 'sleep 1
two; echo $LIMIT $?' \
      'LIMIT=5' 'alias two="(exit 2)"' 'command_resolve() { REPLY=$1; }' 'x=$(id)' 'rm keep' 'if true; then :; fi' '(')" \
      "the prompt runs its builtins and the functions it defined, nothing else"
    assert_equal 0 "$([ -e "$W/sock" ] && echo 1 || echo 0)" "the control socket is gone once the shell has exited"
  fi
else
  echo "harness mode not built (BUILD_AST_HARNESS=OFF): skipped"
fi

rm -rf "$W"
summary
