# `;&` in `case` (POSIX.1-2024)

Status: tasks 1-7, 10 and 11 done; 8 and 9 (JSON, JS tools) open (`BUGS: case-fallthrough-json-tools`).

A clause ending in `;&` goes on with the next clause's list, without testing its patterns:

```sh
case a in a) echo 1 ;& b) echo 2 ;; c) echo 3 ;; esac    # 1 2
```

Gated by `ENABLE_POSIX_2024` (`WITH_POSIX_2024`, `src/features.h`). `;;&` (bash) is not part of this.

## Rules to implement (measured with bash)

| Script | Result |
|---|---|
| `case a in a) false ;& esac; echo $?` | 1 |
| `case a in a) false ;& b) ;; esac; echo $?` | 0: an empty list run last gives 0 |
| `case a in a) false ;& b) echo $? ;; esac` | 1 |
| `a)` returns, breaks, exits or fails under `set -e` | the next list does not run |
| patterns of a clause reached by `;&` | not expanded |

With the option off, `;&` lexes as `;` then `&` and stays a syntax error, as today.

## Design

- A new token `T_SEMI_AND`; the lexer is the gate, so the token never appears with the option off.
- One bit on the clause, `ncasenode.fallthru`. The struct member, the printers and the JSON exist in every
  build; lexer, parser, evaluator and deserializer are gated.
- No new node kind and no new binary AST magic: a new record flag, `FLAG_FALLTHRU`. An older reader would
  ignore it, but no older shish can produce or parse such a script.

## Tasks

In order. Every task leaves a tree that compiles. Line numbers are those of 2026-12-30.

### 0. Baseline

- [ ] `size build/x86_64-linux-gnu/shish` (note `CMAKE_BUILD_TYPE` from `CMakeCache.txt`), and run `ctest`
  once to have the list of tests that fail already.

### 1. Token: `src/parse.h`, `src/parse/parse_tokens.c`

- [ ] `src/parse.h:157` `enum tok_id`: after `TI_ECASE` add `TI_SEMI_AND, /* case fall-through (;&) */`.
- [ ] `src/parse.h:193` `enum tok_flag`: after `T_ECASE` add `T_SEMI_AND = (1 << TI_SEMI_AND),`.
- [ ] Same enum, the last member: **this is now bit 31**, and `1 << 31` overflows `int`:
  ```c
  T_END = (int)(1u << TI_END), /* bit 31: the enum is full */
  ```
- [ ] `src/parse/parse_tokens.c:11`: after the `";;"` row add `{1, ";&"}, /* T_SEMI_AND */`. The table is
  indexed by `TI_*`, so the position matters.
- [ ] Check that nothing orders token values: `grep -rnE 'tok *[<>]=? *[0-9]' src` must stay empty.
  Already checked: `-1` ("no token") differs from bit 31 (`INT_MIN`), `parse_errtok` is `unsigned`,
  `is_keyword()` loops over `TI_NOT..TI_END`, and `parse_keyword()` shifts only up to `TI_WHILE`.

Verify: builds without new warnings; `ctest -R 'if|loop|case|type|command'`;
`./shish -c '{ :; }; type "}"'` still names a keyword.

The token enum is full after this. The next new token needs `uint64` flags or a merge of two bits.

### 2. Lexer: `src/parse/parse_simpletok.c:115`

- [ ] Add `#include "../features.h"`.
- [ ] In `case ';':`, before the `checkdouble:` label (so `|` and `&`, which `goto` it, are not affected):
  ```c
      case ';':
        tok = T_SEMI;

  #if WITH_POSIX_2024
        /* ";&": case fall-through */
        if(source_peeknc(1) == '&') {
          source_skip(); /* ';', the common exit below takes '&' */
          tok = T_SEMI_AND;
          break;
        }
  #endif
  ```
  The `break` leaves the `switch`; the following `break` leaves the loop with `advance == 1`.

Verify: `./shish -c 'echo a ;& '` reports `unexpected token ;&`; `./shish -c 'echo a; & '` is unchanged.

### 3. Tree: `src/tree.h:172`

- [ ] Add the bit **after** `dummy`, not in its place:
  ```c
  struct ncasenode {
    enum kind id;
    unsigned dummy : 1;    /* overlays ncmd.bgnd */
    unsigned fallthru : 1; /* ";&": the next clause's list runs too */
  ```
  `record()` in `tree_serialize.c:220` reads `ncmd.bgnd` for every kind below `N_ARG`, clauses included: a
  flag in the first bit would be written as `FLAG_BGND`.

Nothing else: `tree_newnode()` zeroes the node, `tree_copy()` copies the whole struct with `byte_copy()`
(so function bodies keep the bit), `tree_free()` does not care.

### 4. Parser: `src/parse/parse_case.c:96`

- [ ] Include `../features.h`, and name the terminators above `parse_case()`:
  ```c
  /* what ends a clause, besides "esac" */
  #if WITH_POSIX_2024
  #define T_CLAUSE_END (T_ECASE | T_SEMI_AND)
  #else
  #define T_CLAUSE_END T_ECASE
  #endif
  ```
- [ ] Replace the end of the clause loop:
  ```c
      (*cptr)->ncasenode.cmds = parse_compound_list(p, T_ESAC | T_CLAUSE_END);

      /* expect esac, ;; or ;& */
      if(!parse_expect(p, P_DEFAULT, T_ESAC | T_CLAUSE_END, node))
        return NULL;

      if(p->tok & T_ESAC)
        break;

  #if WITH_POSIX_2024
      (*cptr)->ncasenode.fallthru = !!(p->tok & T_SEMI_AND);
  #endif
      tree_skip(cptr);
  ```
- [ ] Extend the comment above the function with one line: `;& goes on with the next list (POSIX.1-2024)`.

`parse_compound_list()` needs no change: `parse_list()` returns NULL at either terminator, which ends the
list. `parse_list.c` and `parse_end.c` must not list the token; that keeps a stray `;&` an error.

Verify: `printf 'case a in a) echo 1;& b) echo 2;; esac\n' | ./shish -n` is silent.

### 5. Evaluator: `src/eval/eval_case.c`

- [ ] Include `../features.h` and `../sh.h`.
- [ ] Add above `eval_case()`:
  ```c
  /* runs the matched clause's list, and those it falls through to */
  static int
  eval_case_body(struct eval* e, union node* node) {
  #if WITH_POSIX_2024
    /* only the last list may be a tail command */
    int ex = e->flags & E_EXIT;

    e->flags &= ~E_EXIT;

    for(; node->ncasenode.fallthru && node->next; node = node->next) {
      sh->exitcode = eval_tree(e, node->ncasenode.cmds, E_LIST);

      if(EVAL_UNWINDING())
        return sh->exitcode;

      TRACE(TRACE_EVAL, "case.fallthru", trace_int("status", sh->exitcode));
    }

    e->flags |= ex;
  #endif

    return eval_tree(e, node->ncasenode.cmds, E_LIST);
  }
  ```
- [ ] In the match branch of `eval_case()` (line 110) replace
  `return eval_tree(e, node->ncasenode.cmds, E_LIST);` with `return eval_case_body(e, node);`.

Without the `E_EXIT` handling a `case` that is the last command of `-c`, `( )`, `$( )` or a pipeline stage
would exec or exit in its first list and never fall through.

Verify: the table above, plus
`./shish -c 'case a in a) /bin/echo 1 ;& b) /bin/echo 2 ;; esac'`,
`./shish -c 'echo | case a in a) echo 1 ;& b) echo 2 ;; esac'`.

### 6. Printer: `src/tree/tree_cat.c:375`

Used by `shformat`, `set -x`, function listing.

- [ ] Replace the `;;` line of `case N_CASENODE:`:
  ```c
      stralloc_cats(sa, sep == NULL ? " " : "");
      stralloc_cats(sa, node->ncasenode.fallthru ? ";&" : ";;");
  ```

Verify: `echo 'case a in a) x;& b) y;; esac' | ./shformat` keeps `;&`, and formatting its output again
gives the same text.

### 7. Binary AST: `src/tree_ser.h`, `src/tree/tree_serialize.c`, `tree_deserialize.c`

- [ ] `src/tree_ser.h:21`: add `FLAG_FALLTHRU = 1u << 8, /* case_item ending in ;& */`.
- [ ] `tree_serialize.c:257`:
  ```c
      case N_CASENODE:
        if(n->ncasenode.fallthru)
          flags |= FLAG_FALLTHRU;

        break;
  ```
- [ ] `tree_deserialize.c:332`, first lines of `case N_CASENODE:` (include `../features.h`). A build without
  the feature must reject the blob, not run it with other behavior:
  ```c
  #if WITH_POSIX_2024
        n->ncasenode.fallthru = !!(flags & FLAG_FALLTHRU);
  #else
        if(flags & FLAG_FALLTHRU) {
          ser->err = TREE_SER_ERR_KIND;
          return NULL;
        }
  #endif
  ```

Verify (needs `BUILD_BINARY_AST`, `BUILD_SHPARSE`):
`shparse -S -o a.ast s.sh && shish a.ast` prints what `shish s.sh` prints; the same with `-I` and `-T`.

### 8. JSON: `src/ast/ast_node.c:64`

- [ ] In `case N_CASENODE:` before the kids, as `has_in` is written for `for`:
  ```c
      if(n->ncasenode.fallthru)
        json_kuint(j, "fallthru", 1);
  ```

Verify: `shparse -c 'case a in a) x;& esac'` contains `"fallthru":1`; without `;&` the JSON is unchanged.

### 9. JavaScript tools: `tools/`

- [ ] `ast/binary.js:63`: add `F_FALLTHRU = 256`.
- [ ] `ast/binary.js:295` (`toBinary`): `if(n.kind == 'case_item' && n.fallthru) flags |= F_FALLTHRU;`
- [ ] `ast/binary.js:515` (`toJSON`): `if(flags & F_FALLTHRU) n.fallthru = 1;`
- [ ] `ast/printer.js:293`: `operator(n.fallthru ? ';&' : ';;', n)`.
- [ ] `ast/printer.js`: the three places that look for `;;` must take `;&` too: line 357
  (`/^(;;|;&|\))$/`), lines 406 and 440 (`/^;[;&]$/.test(t.text)`).
- [ ] `shast-lib.js:16-19`: append `'has_fallthru'` to `FLAG_NAMES`, `'fallthru'` to `FLAG_SHORT` and to
  `SHORT_ORDER`.
- [ ] `tools/INDEX.md:59`: `pats, cmds, fallthru`.

Verify: `shast.js -s s.sh` keeps `;&` (also with `--layout`); `shparse s.sh | shast.js -b` equals
`shparse -S s.sh` byte for byte; `shast.js -d a.ast` shows the flag.

### 10. Tests

- [ ] `tests/fixed.sh`, before `summary`. The `eval` guard skips builds with the option off:
  ```sh
  ## fixes/567: ";&" in case goes on with the next list (POSIX.1-2024).
  # skipped when built with ENABLE_POSIX_2024=OFF
  if (eval 'case a in a) ;& esac') 2>/dev/null; then
    eval '
    assert_equal "1 2" "$(echo $(case a in a) echo 1 ;& b) echo 2 ;; c) echo 3 ;; esac))" ";& runs the next list"
    assert_equal "1 2 3" "$(echo $(case a in a) echo 1 ;& b) echo 2 ;& c) echo 3 ;; esac))" ";& chains"
    assert_equal "2" "$(case b in a) echo 1 ;& b) echo 2 ;; esac)" "a clause reached by its pattern"
    assert_equal "1" "$(case a in a) echo 1 ;& esac)" ";& before esac"
    assert_equal "1 2" "$(echo $(case a in a) echo 1 ;& b$(echo x >&2)) echo 2 ;; esac 2>&1))" "no pattern of the next clause is expanded"
    case a in a) false ;& esac; assert_equal 1 $? "status of the last list"
    case a in a) false ;& b) ;; esac; assert_equal 0 $? "an empty last list gives 0"
    assert_equal 1 "$(case a in a) false ;& b) echo $? ;; esac)" "\$? in the next list"
    f() { case a in a) return 3 ;& b) echo no ;; esac; }
    assert_equal ":3" "$(f; echo ":$?")" "return does not fall through"
    assert_equal "" "$(set -e; case a in a) false ;& b) echo no ;; esac)" "set -e does not fall through"
    assert_equal "1 2" "$(echo $(for i in 1; do case a in a) echo 1 ;& b) echo 2; break ;; esac; done))" "break in a later list"
    f() { case a in a) echo 1 ;& b) echo 2 ;; esac; }
    assert_equal "1 2" "$(echo $(f))" "a function body keeps ;&"
    assert_equal "1 2" "$(echo $(echo | case a in a) echo 1 ;& b) /bin/echo 2 ;; esac))" "in a pipeline stage"
    '
  fi
  ```
- [ ] `tests/binary-ast.sh`: add a `;&` script to the run-the-same and `shformat` round-trip checks, inside
  the same guard, and to the `shast.js` byte comparison.
- [ ] `tests/shparse-ext.sh`: not needed, `;&` is no `shparse` extension.

Verify: the new assertions fail on the baseline binary and pass now; `ctest` shows no new failure.

### 11. The option off

- [ ] `cmake/Options.cmake:130,134`: the comment and option text read `$'...' and ;& in case`.
- [ ] `cmake -S . -B build/x86_64-linux-gnu -DENABLE_POSIX_2024=OFF && cmake --build build/x86_64-linux-gnu -j`,
  `./shish -c 'case a in a) ;& esac'` is a syntax error, `ctest -R fixed` passes.
- [ ] Reconfigure with `-DENABLE_POSIX_2024=ON` and rebuild.

Autotools needs nothing: it has no switch, and `features.h` defaults to on.

### 12. Docs and record

- [ ] `doc/syntax.md`: move `;&` from the gaps table to the options row of `$'...'`; `;;&` stays a gap.
- [ ] `doc/building.md:91` (the option's text), `doc/binary-ast.md:108` (`case_item`: flag 8, `;&`).
- [ ] `BUGS`: remove `case-fallthrough-unsupported`.
- [ ] `fixes/567-case-semi-and.patch` (`git diff` of the sources), `ChangeLog` entry.
- [ ] Set the status line here to done.
- [ ] `size` again and compare with task 0 (expected: well under 200 bytes). Then full build,
  `cmake --install`, commit, push to `origin` and `local`.
