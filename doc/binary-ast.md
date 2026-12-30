# Binary AST format

The syntax tree of a shell script as written by `shparse -S` / `-I` / `-T` and `tools/shast.js -b`, and read by
`shish`, `shformat`, `shparse -D` and `tools/shast.js`. Sources: `src/tree_ser.h`,
`src/tree/tree_serialize.c`, `src/tree/tree_deserialize.c`, `tools/ast/binary.js`.

The same tree and options give the same bytes. The format carries no version number: a change of layout
does not change the magic, so read a blob with the build that wrote it.

## Notation

| Term | Encoding |
|---|---|
| `uint` | unsigned LEB128: 7 bits a byte, low part first, bit 7 set if more follow |
| `int` | zigzag, then `uint`: `(v << 1) ^ (v >> 63)` |
| `string` | with an atom table: `uint` atom index. Inline: `uint` length, bytes |
| `ref` | `uint`: offset of a list from the end of the magic, plus 1. 0 is none |
| `list` | `uint` count, then that many records |
| `record` | one node: `uint` header, fields |
| `[x]` | `x` is present only if its flag is set |

Strings are bytes, not NUL-terminated, with no encoding implied.

## Blob

```
magic   00 41 53 54 02     strings in an atom table      (shparse -S)
        00 41 53 54 03     strings inline                (shparse -I)
        00 41 53 54 04     a stream of blobs             (shparse -T)
root    ref
atoms   uint count, then count times: uint length, bytes  (only with magic ..02)
lists
```

- A `ref` points to a list that precedes the referring record. The root list is last.
- Atoms are ordered by number of uses, most first; then by length, shortest first; then bytewise.
- A script without commands and comments has `root` 0 and no lists.

## Stream

`shparse -T` writes one blob per top-level command, so that a reader can run a command as soon as its blob has
arrived, in the memory of the one before.

```
magic   00 41 53 54 04
chunks  uint length, then length bytes: a blob with the magic ..03 (strings inline), of one command
end     uint 0
```

- A chunk is complete in itself: its refs count from the end of its own magic, and it has no atom table. A chunk
  inside a chunk is an error.
- Comments are not written. A function defined in one chunk is called from a later one: the shell copies a
  definition, it does not keep the tree.
- `shish` runs each chunk as it is read, then reuses the arena; `shformat` and `shparse -D` join the chunks into
  one list. A stream cut short, or with a bad chunk, runs what came before and then reports
  "not a valid binary AST" with status 2.
- A command that reads stdin when the stream itself is stdin competes with the reader for the bytes: what is
  already buffered is not given back (the text loop does that with `sh_unread_stdin()`, the chunk loop does not).

## Records

```
header = kind | flags << 6
```

A single node where a list is expected is a list of count 1.

### Flags

| Bit | Value | Name | Meaning |
|---|---|---|---|
| 0 | 1 | `has_loc` | a location is present |
| 1 | 2 | `has_name` | the name string is present |
| 2 | 4 | `has_word` | a word record follows |
| 3 | 8 | `wrap` | the record only groups a branch or word; it is not part of the tree |
| 4 | 16 | `has_varn` | `for`: the variable name is present |
| 5 | 32 | `has_in` | `for`: written with `in` |
| 6 | 64 | `bgnd` | a command followed by `&` |
| 7 | 128 | `posix` | `time -p` |

### Location

```
string file, uint line, uint column, uint offset
```

`line` and `column` count from 1, `offset` from 0, all in bytes of the script. Inside backquotes the three
start over at the substitution's text.

### Kinds

In the field lists, `list` and `record` are stored in place. A *branch* is one record; a branch of none or
several commands is a `list` record with flag `wrap`, which the reader removes.

| Kind | Name | Fields, in order |
|---|---|---|
| 0 | `simple_command` | list: `assignment`, argument and `redirect` records |
| 1 | `pipeline` | list: commands |
| 2 | `and` | branch left, branch right |
| 3 | `or` | branch left, branch right |
| 4 | `not` | branch |
| 5 | `time` | branch |
| 6 | `list` | ref rdir, list |
| 7 | `subshell` | ref rdir, list |
| 8 | `brace_group` | ref rdir, list |
| 9 | `for_clause` | ref rdir, ref args, [string varn], [location], list body |
| 10 | `case_clause` | ref rdir, branch word, list of `case_item` |
| 11 | `case_item` | list patterns, list commands; flag 256: ends in `;&` |
| 12 | `if_clause` | ref rdir, uint 2 or 3, branch test, branch then, with 3: branch else |
| 13 | `while_clause` | ref rdir, branch test, list body |
| 14 | `until_clause` | ref rdir, branch test, list body |
| 15 | `function_definition` | [string name], [location], list body |
| 16 | `word` | list: parts |
| 17 | `assignment` | list: parts |
| 18 | `redirect` | uint flag, int fd, uint 0, ref delimiter, [record word] |
| 19 | `string` | uint flag, string, [location] |
| 20 | `command_substitution` | uint flag, list commands |
| 21 | `parameter_expansion` | uint flag, [string name], int number, [location], [branch word] |
| 22 | `arithmetic_expansion` | uint flag, ref expression |
| 23 | `number` | int value, uint base |
| 24 | `paren_expr` | ref |
| 25 | `conditional_expr` | ref condition, ref true, ref false |
| 26..44 | `logical_or` `logical_and` `bitwise_or` `bitwise_xor` `bitwise_and` `equal` `not_equal` `less_than` `greater_than` `greater_equal` `less_equal` `shift_left` `shift_right` `add` `subtract` `multiply` `divide` `modulo` `exponent` | branch left, branch right |
| 45..52 | `unary_minus` `unary_plus` `logical_not` `bitwise_not` `pre_decrement` `pre_increment` `post_decrement` `post_increment` | ref operand |
| 53..63 | `assign` `add_assign` `sub_assign` `mul_assign` `div_assign` `mod_assign` `shl_assign` `shr_assign` `and_assign` `xor_assign` `or_assign` | branch left, branch right |

All 64 kind numbers are in use.

### Comment

```
uint 256, string file, uint line, uint column, uint offset, string text
```

- Written only by `shparse -C` and by `shast.js -b` from JSON holding `comment` objects.
- An item of a command list, included in the list's count. It is not a node: readers skip it.
- 256 is the header of a `simple_command` with `has_word`, which no command has.
- `text` starts with `#`. Comment lines that follow each other in one column are one record, their line
  breaks and indentation included; a `#!` first line is a record of its own.
- With `-P`, `file` is empty and `line`, `column`, `offset` are 0.

## Flag fields

`string`, `parameter_expansion`, `command_substitution` and `arithmetic_expansion` (`src/expand.h`):

| Value | Meaning |
|---|---|
| `0x0000f` | quoting: 0 none, 1 double, 2 single, 3 expression |
| `0x000f0` | special parameter: `0x10` `$#`, `0x20` `$*`, `0x30` `$@`, `0x40` `$?`, `0x50` `$-`, `0x60` `$!`, `0x70` positional, `0x80` `$$` |
| `0x00f00` | operator: `0x000` `-`, `0x100` `=`, `0x200` `?`, `0x300` `+`, `0x400` `%`, `0x500` `%%`, `0x600` `#`, `0x700` `##`, `0x800` range |
| `0x01000` | `${#name}` |
| `0x02000` | operator written with `:` |
| `0x04000` | no field splitting |
| `0x08000` | written with a backslash |
| `0x10000` | subject to pathname expansion |
| `0x20000` | inside arithmetic |
| `0x40000` | written with backquotes |
| `0x80000` | here-document body |
| `0x100000` | written empty quotes |

`redirect` (`src/redir.h`): `0x001` input, `0x002` output, `0x004` open, `0x008` duplicate, `0x010`
here-document, `0x020` strip tabs, `0x040` append, `0x080` clobber, `0x100` open at once.

## Example

`echo hi >out # c`, written by `shparse -C -P -S`, as listed by `shast.js -d` (bytes in octal):

```
0000  000 101 123 124 002              magic
0005  024                              root @0024
0006  005                              atoms 5
0007  000                              atom #0 len=0 ""
0008  002 'h' 'i'                      atom #1 len=2 "hi"
0011  003 '#' ' ' 'c'                  atom #2 len=3 "# c"
0015  003 'o' 'u' 't'                  atom #3 len=3 "out"
0019  004 'e' 'c' 'h' 'o'              atom #4 len=4 "echo"
0024  002                              root[2]
0025  000                              simple_command
      003                              (3)
0027  020                               ├word                      echo
      001                               │(1)
0029  023 000 004                       │ └string                  echo
0032  020                               ├word                      hi
      001                               │(1)
0034  023 000 001                       │ └string                  hi
0037  222 002 006 002 000 000           └redirect                  OUT|OPEN fd=1 unused=0 delim=-
0043  220 004                             └word                    out
      001                                  (1)
0046  023 000 003                           └string                out
0049  200 002 000 000 000 000 002      comment                     "# c"                                       0:0 @0
```

The root reference is 20 (`024`): the list at offset 5 + 20 - 1 = 24.
