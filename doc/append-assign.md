# Plan: `name+=word` (append assignment)

Status: **shelved** (2026-12-24): not to be implemented unless something really needs it.

A deliberate exception to the POSIX-only rule, compiled in only with
`-DENABLE_APPEND_ASSIGN=ON` (default `OFF`).

## 0. Read first: libtool does not need this

GNU libtool (2.4.2, 2.4.6, 2.5.4 as found in this tree) probes for `+=` and falls back:

```sh
# 2.4.6, run in the current shell
test -z "$_G_HAVE_PLUSEQ_OP" && __PLUSEQ_TEST="a" &&
  __PLUSEQ_TEST+=" b" 2>/dev/null && test "a b" = "$__PLUSEQ_TEST"
# 2.4.2, run in a subshell
(eval 'x=a; x+=" b"; test "a b" = "$x"') 2>/dev/null
```

`shish` fails the probe today and libtool takes `eval "$1=\$$1\$2"`.

What did stop libtool under `shish` was an `else`-block bug, since fixed (`fixes/516`).

What this feature does buy:

- scripts that use `+=` without probing, or run with `_G_HAVE_PLUSEQ_OP=yes` preset;
- faster `func_append`: appending in place instead of rebuilding the string each time (measure, step 7).

Not verified: libtool releases older than 2.4.2.

## 1. Behaviour

With the option `ON`, a word in assignment position whose text is an unquoted valid name followed
by `+=` is an assignment.

| input | result |
|---|---|
| `a=x; a+=y` | `a` is `xy` |
| `unset a; a+=y` (also under `set -u`) | `a` is `y`, no error |
| `a=x; a+=` | `a` stays `x` |
| `a=1 a+=2` | `12` (each assignment sees the one before) |
| `a=x; a+=y cmd` | `cmd` gets `a=xy`; afterwards `a` is `x` |
| `a=x; a+=y export -p` (special builtin) | `a` stays `xy` |
| `a=x; f() { local a=l; a+=y; }; f` | local is `ly`, global stays `x` |
| `a=x; f() { a+=y; }; f` | global is `xy` |
| exported `a`, then `a+=y` | still exported, child sees the new value |
| `set -a; a+=y` | exported |
| `readonly a; a+=y` | same message and exit as `a=y` |
| `PATH+=:/x` | command hash forgotten, as for `PATH=` |
| `a+=~/d`, `a+=p:~/d` | tilde expands as after `=` |
| `a+=$x` with `x='1 2'` | no field splitting, no globbing |
| `set -x; a+=$x` | trace shows `a+=` and the expanded `$x`, not the joined value |
| `RANDOM+=5` | appends to the stored value and reseeds with it |

Not assignments, unchanged (command lookup or plain argument):
`echo a+=b`, `"a"+=1`, `a"+"=1`, `a\+=1`, `a+\=1`, `$x+=1`, `1a+=2`, `a-b+=1`.

Out of scope: arrays; integer append (there is no `declare -i`); `export a+=b`, `readonly a+=b`,
`local a+=b` (they keep reporting "not a valid identifier"; libtool does not use them).

## 2. Design

The parser only *classifies* the word. The `+` stays in the word text, so the tree, the binary
AST, `shformat` and `shparse` JSON keep their formats. The evaluator removes the `+` and appends.

### 2.1 Lexer: `src/parse/parse_unquoted.c`

Insert **before** `if(p->tok == T_NAME && !parse_isfname(c, p->sa.len)) p->tok = T_WORD;`:

```c
#if APPEND_ASSIGN
    if(c == '+' && p->tok == T_NAME && parse_validname(&p->sa)) {
      char next;

      if(source_peekn(&next, 1) > 0 && next == '=')
        p->tok = T_ASSIGN;
    }
#endif
```

- `source_peekn(&c, 0)` is the current character, `1` the one after it, line continuations skipped.
- `parse_validname()` also rejects an empty name, and the `-` that `parse_isfname()` lets through.
- Detecting at `+`, not backwards at `=`, keeps `a\+=1` a word.

### 2.2 Setter: new `src/var/var_append.c`

```c
/* name=word appended to the variable's value, in the scope var_setsa() would set.
 *
 *   stralloc*  sa     "name=word"; the "+" already removed
 *   int        flags  V_DEFAULT, V_EXPORT, V_LOCAL
 * returns NULL for a readonly variable
 * ----------------------------------------------------------------------- */
struct var* var_append(stralloc* sa, int flags);
```

1. `var = var_create(sa->s, flags)`.
2. Readonly: the message of `var_setsa()`, return `NULL`.
3. `var->sa.a == 0` means the buffer is borrowed from a shadowed variable (`var_create()` copies
   `s` and `len`, not `offset`). Take a private copy first: `stralloc_init()`, `stralloc_copyb()`.
4. `V_UNSET`, or no `=` yet (`sa.len == var->len`): set `sa.len = var->len`, append `=`.
5. `stralloc_catb(&var->sa, word, wordlen)`, `stralloc_nul()`, `var->offset = var->len + 1`.
6. Flags as `var_setsa()`: add `flags`, add `V_EXPORT` under `set -a`, clear `V_UNSET`.
7. `RANDOM`: `var_random_assign()` with the new value.

Step 3 covers the temporary scope: the new `V_LOCAL` entry of `a+=y cmd` already shows the
caller's value, and writing to the private copy leaves the caller's untouched.

The whole file is inside `#if APPEND_ASSIGN`, so CMake and autotools need no source filter.
Declare it in `src/var.h` under the same guard.

`var_setsa()` also handles `V_FREESTR` buffers. Check during step 3 whether a variable can reach
`var_append()` with that flag set; if so, keep its ownership bit as is.

### 2.3 Evaluator: assignment loop of `src/eval/eval_simple_command.c`

Not in `expand_vars()`: all words are expanded before any is set, so `a=1 a+=2` needs the old
value at set time. After the `set -x` print (which must still see `a+=`):

```c
#if APPEND_ASSIGN
      {
        size_t eq = byte_chr(sa.s, sa.len, '=');

        if(eq && sa.s[eq - 1] == '+') {
          byte_copy(&sa.s[eq - 1], sa.len - eq + 1, &sa.s[eq]); /* drops the "+" and keeps the NUL */
          sa.len--;
          append = 1;
        }
      }
#endif
```

then call `var_append()` instead of `var_setsa()` when `append`. The `+` must be gone before any
`var_*` call: `var_lexhash()` stops only at `=`, so `a+` would become a variable of its own.
`byte_copy()` copies forward, which is safe for this overlap.

The name cannot end in `+` for any other reason: only the lexer branch of 2.1 (or a hand-made
binary AST) puts `+=` in an `N_ASSIGN`.

## 3. Build switch

`cmake/Options.cmake`, next to `option_trace()`, called from the same place:

```cmake
macro(option_append_assign)
  option(ENABLE_APPEND_ASSIGN "Accept name+=word (not POSIX; bash and ksh have it)" OFF)

  if(ENABLE_APPEND_ASSIGN)
    add_definitions(-DAPPEND_ASSIGN=1)
  endif()
endmacro()
```

`add_definitions()` reaches `libshell`, `shish`, `shformat`, `shparse`, `shutil` and the reactor.

`cmake/Report.cmake`: `report_source("name+=word" ENABLE_APPEND_ASSIGN "yes" "no")`.

Autotools (separate, optional step; only CMake was asked for): `AC_ARG_ENABLE([append-assign], ...)`
adding `-DAPPEND_ASSIGN=1` to `CPPFLAGS`.

Why `OFF`: with it on, `a+=1` stops being a command name, which POSIX allows it to be.

### Binary AST across builds

A blob made by an `ON` `shparse -S` holds `a+=1` as an assignment. An `OFF` shell that runs it
creates a variable named `a+`. Accepted: document it in `doc/binary-ast.md`, no version bump.

## 4. Tests

In the root `CMakeLists.txt`, next to the `binary-ast.sh` filter:
register `tests/append-assign.sh` only when `ENABLE_APPEND_ASSIGN`, and
`tests/append-assign-off.sh` only when not. A test that skips itself would hide a broken build.

`append-assign.sh`:

- every row of the table in section 1, and every "not an assignment" case;
- both libtool probes of section 0, verbatim;
- `func_append() { eval "$1+=\$2"; }` called inside a function, 1000 appends, compare length;
- multibyte and newline values; `a+=$(printf 'x\n')` drops the trailing newline.

`append-assign-off.sh`: `a+=1` is "not found" with status 127 and sets no variable.

## 5. Order of work, each step checked

| # | step | check |
|---|---|---|
| 0 | a concrete script that needs `+=` and cannot probe for it | named here before any code |
| 1 | baseline: `MinSizeRel` `size`, `ctest`, `wc -l` of the touched files | recorded |
| 2 | CMake option, report line, the two test files | `OFF` configures, `ctest` as baseline |
| 3 | `var_append.c`, `var.h` | `ON` and `OFF` compile without new warnings |
| 4 | evaluator branch | no behaviour yet (the lexer still says word) |
| 5 | lexer branch | `append-assign.sh` green with `ON`; `OFF` test green |
| 6 | round trips with `ON`: `shformat`, `shparse` then `shast.js`, binary AST run | output text keeps `a+=` |
| 7 | measure: `size` both ways; 10000 `func_append`s with `+=` and with the fallback; `valgrind` | `OFF` size equals baseline |
| 8 | libtool: compile and link with `ON`, compare with `dash` | same files in `.libs`, probe sets `_G_HAVE_PLUSEQ_OP=yes` |
| 9 | docs: `README.md` option list, `doc/building.md`, `doc/conformance.md` (extension), `ChangeLog`, indexes | |

Expected cost, to be checked: about 50 lines and a few hundred bytes with `ON`, nothing with `OFF`.

For step 8, the `libtool` in `/usr/local/bin` on the development machine is configured for a
dietlibc `ar` that is not installed; use a copy with `AR=ar RANLIB=ranlib`.
