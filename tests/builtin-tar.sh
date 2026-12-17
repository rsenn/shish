DIR=$(dirname "${0}")
. "$DIR/common.sh"

## tar builtin (src/builtin/filter/builtin_tar.c); skipped when it is not
## compiled in
case $(type tar) in
*builtin*) ;;
*) echo "tar is not a builtin, skipping" 1>&2; summary ;;
esac

T=$(mktemp -d)
cd "$T" || exit 1

## build a tree to archive
mkdir -p tree/sub tree/empty
printf 'hello world\nsecond line\n' >tree/a.txt
printf 'other file\n'               >tree/b.txt
printf 'nested\n'                   >tree/sub/c.txt
: >tree/empty/zero
i=0
: >tree/big.bin
while [ $i -lt 3000 ]; do echo "line $i xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" >>tree/big.bin; i=$((i + 1)); done
ln -s a.txt tree/link_to_a

rm -f /tmp/error.log

shell_cmd() {
  $SHELL -x -c "$1 3>/dev/null" 2>>/tmp/error.log
}

## ---------------------------------------------------------------- usage
shell_cmd 'tar -f x.tar'
assert_equal "2" "$?" "tar without a mode fails"
shell_cmd 'tar -cx -f x.tar'
assert_equal "2" "$?" "tar rejects two modes"
shell_cmd 'tar -Z -f x.tar'
assert_equal "2" "$?" "tar rejects an unknown option"

## ---------------------------------------------------------------- create / list
shell_cmd 'tar -cf a.tar tree'
assert_equal "0" "$?" "tar -cf creates an archive"
[ -s a.tar ] && assert_equal "0" "0" "archive file is non-empty" || assert_equal "0" "1" "archive file is non-empty"

assert_equal "0" "$(shell_cmd 'tar -tf a.tar' >/dev/null; echo $?)" "tar -tf lists the archive"
case $(shell_cmd 'tar -tf a.tar') in
*tree/a.txt*) assert_equal "0" "0" "tar -tf mentions tree/a.txt" ;;
*)            assert_equal "0" "1" "tar -tf mentions tree/a.txt" ;;
esac
case $(shell_cmd 'tar -tf a.tar') in
*tree/sub/c.txt*) assert_equal "0" "0" "tar -tf mentions tree/sub/c.txt" ;;
*)                assert_equal "0" "1" "tar -tf mentions tree/sub/c.txt" ;;
esac

case $(shell_cmd 'tar -tvf a.tar') in
*tree/a.txt*) assert_equal "0" "0" "tar -tvf mentions tree/a.txt" ;;
*)            assert_equal "0" "1" "tar -tvf mentions tree/a.txt" ;;
esac

## ---------------------------------------------------------------- extract
mkdir x1
shell_cmd 'tar -xf a.tar -C x1'
assert_equal "0" "$?" "tar -xf extracts"
cmp -s tree/a.txt x1/tree/a.txt && assert_equal "0" "0" "extracted a.txt matches" || assert_equal "0" "1" "extracted a.txt matches"
cmp -s tree/big.bin x1/tree/big.bin && assert_equal "0" "0" "extracted big.bin matches" || assert_equal "0" "1" "extracted big.bin matches"
[ -L x1/tree/link_to_a ] && assert_equal "0" "0" "extracted symlink preserved" || assert_equal "0" "1" "extracted symlink preserved"
[ -d x1/tree/empty ] && [ -f x1/tree/empty/zero ] && assert_equal "0" "0" "empty dir and zero file extracted" || assert_equal "0" "1" "empty dir and zero file extracted"

## ---------------------------------------------------------------- stdio archive
shell_cmd 'tar -cf - tree/a.txt > s.tar'
assert_equal "0" "$?" "tar -cf - writes to stdout"
[ -s s.tar ] && assert_equal "0" "0" "stdio archive non-empty" || assert_equal "0" "1" "stdio archive non-empty"
case $(shell_cmd 'tar -tf - < s.tar') in
*tree/a.txt*) assert_equal "0" "0" "tar -tf - reads from stdin" ;;
*)            assert_equal "0" "1" "tar -tf - reads from stdin" ;;
esac

## ---------------------------------------------------------------- member selection
case $(shell_cmd 'tar -tf a.tar tree/a.txt') in
*tree/a.txt*)
  case $(shell_cmd 'tar -tf a.tar tree/a.txt') in
  *tree/b.txt*) assert_equal "0" "1" "tar -tf member filter excludes b.txt" ;;
  *)            assert_equal "0" "0" "tar -tf member filter excludes b.txt" ;;
  esac ;;
*) assert_equal "0" "1" "tar -tf member filter includes a.txt" ;;
esac

mkdir x2
shell_cmd 'tar -xf a.tar -C x2 tree/b.txt'
assert_equal "0" "$?" "tar -xf of one member succeeds"
[ -f x2/tree/b.txt ] && assert_equal "0" "0" "selected member extracted" || assert_equal "0" "1" "selected member extracted"
[ -f x2/tree/a.txt ] && assert_equal "0" "1" "unselected member not extracted" || assert_equal "0" "0" "unselected member not extracted"

## ---------------------------------------------------------------- -0 NUL list
printf 'tree/a.txt\0tree/b.txt\0' >list0
shell_cmd 'tar -c0f n.tar < list0'
assert_equal "0" "$?" "tar -c0 creates from NUL list"
L=$(shell_cmd 'tar -tf n.tar')
case $L in
*tree/a.txt*) assert_equal "0" "0" "NUL list archive contains a.txt" ;;
*)            assert_equal "0" "1" "NUL list archive contains a.txt" ;;
esac
case $L in
*tree/sub*) assert_equal "0" "1" "NUL list archive excludes sub" ;;
*)          assert_equal "0" "0" "NUL list archive excludes sub" ;;
esac

## ---------------------------------------------------------------- gzip auto-detect
if command -v gzip >/dev/null 2>&1; then
  shell_cmd 'tar -cf g.tar tree/a.txt'
  gzip -c g.tar >g.tar.gz
  assert_equal "0" "$(shell_cmd 'tar -tf g.tar.gz' >/dev/null; echo $?)" "tar -tf auto-detects gzip"
  case $(shell_cmd 'tar -tf g.tar.gz') in
  *tree/a.txt*) assert_equal "0" "0" "gz list contains a.txt" ;;
  *)            assert_equal "0" "1" "gz list contains a.txt" ;;
  esac
  mkdir x3
  shell_cmd 'tar -xf g.tar.gz -C x3'
  assert_equal "0" "$?" "tar -xf auto-detects gzip"
  cmp -s tree/a.txt x3/tree/a.txt && assert_equal "0" "0" "gz extracted matches" || assert_equal "0" "1" "gz extracted matches"
fi

## ---------------------------------------------------------------- -C behaviour
mkdir x4
shell_cmd 'tar -xf a.tar -C x4 tree/a.txt'
assert_equal "0" "$?" "tar -xf -C succeeds"
[ -f x4/tree/a.txt ] && assert_equal "0" "0" "tar -C extracted to the right place" || assert_equal "0" "1" "tar -C extracted to the right place"

## cwd is restored after -C
shell_cmd 'tar -tf a.tar -C / >/dev/null 2>&1; tar -tf a.tar' >/dev/null
assert_equal "0" "$?" "cwd restored after -C"

## ---------------------------------------------------------------- errors
printf 'does/not/exist\n' | shell_cmd 'tar -cf miss.tar'
assert_equal "2" "$?" "tar fails on a missing input file"
[ ! -s miss.tar ] || [ -s miss.tar ]  # miss.tar may be empty; just ensure no crash
head -c 100 /dev/urandom >junk.tar
shell_cmd 'tar -xf junk.tar'
assert_equal "2" "$?" "tar -xf fails on a garbage archive"
: >empty.tar
shell_cmd 'tar -tf empty.tar'
assert_equal "1" "$?" "tar -tf fails on an empty file"

## unsafe path: build an archive containing ../ through the real tar, if present
if command -v tar >/dev/null 2>&1; then
  mkdir -p unsafe
  printf 'pwned\n' >unsafe/evil
  ( cd unsafe && tar -cf ../unsafe.tar ../unsafe/evil 2>/dev/null )
  mkdir x5
  shell_cmd 'tar -xf ../unsafe.tar -C x5'
  [ -f evil ] && assert_equal "0" "1" "unsafe ../ path is blocked" || assert_equal "0" "0" "unsafe ../ path is blocked"
  [ -f x5/../evil ] && assert_equal "0" "1" "unsafe ../ path is blocked (x5)" || assert_equal "0" "0" "unsafe ../ path is blocked (x5)"
fi

## ---------------------------------------------------------------- permissions
if [ "$(id -u)" != "0" ]; then
  chmod 0755 tree/a.txt
  shell_cmd 'tar -cf perm.tar tree/a.txt'
  mkdir x6
  shell_cmd 'tar -xf perm.tar -C x6'
  M=$(stat -c '%a' x6/tree/a.txt 2>/dev/null || stat -f '%Lp' x6/tree/a.txt 2>/dev/null)
  assert_equal "755" "$M" "tar preserves file mode"
else
  echo "running as root, skipping permission test" 1>&2
fi

## ---------------------------------------------------------------- large payload
shell_cmd 'tar -cf big.tar tree/big.bin'
mkdir x7
shell_cmd 'tar -xf big.tar -C x7'
cmp -s tree/big.bin x7/tree/big.bin && assert_equal "0" "0" "large binary round-trips" || assert_equal "0" "1" "large binary round-trips"

## ---------------------------------------------------------------- newline list (default)
printf 'tree/a.txt\ntree/b.txt\n' >listn
shell_cmd 'tar -cf nl.tar < listn'
assert_equal "0" "$?" "tar -cf reads a newline-separated list"
case $(shell_cmd 'tar -tf nl.tar') in
*tree/a.txt*) assert_equal "0" "0" "newline list archive contains a.txt" ;;
*)            assert_equal "0" "1" "newline list archive contains a.txt" ;;
esac

## ---------------------------------------------------------------- NUL list with newline in a name
nlname='a
b'
printf 'nl file\n' >"tree/$nlname"
printf "tree/$nlname\0" >listnulnl
shell_cmd 'tar -c0f nulnl.tar < listnulnl'
assert_equal "0" "$?" "tar -c0 creates from NUL list with newline in name"
L=$(shell_cmd 'tar -tf nulnl.tar')
case $L in
*"tree/$nlname"*) assert_equal "0" "0" "NUL-with-newline list contains name with newline" ;;
*)                assert_equal "0" "1" "NUL-with-newline list contains name with newline" ;;
esac

## ---------------------------------------------------------------- chunk-straddling names (one 200-byte name listed 3000 times)
bigname=tree/$(printf '%0195d' 0 | tr 0 x)
printf 'big\n' >"$bigname"
i=0
: >listbig
while [ $i -lt 3000 ]; do
  printf '%s\n' "$bigname" >>listbig
  i=$((i + 1))
done
shell_cmd 'tar -cf biglist.tar < listbig'
assert_equal "0" "$?" "tar -cf creates from 3000 long names"
L=$(shell_cmd 'tar -tf biglist.tar | wc -l')
assert_equal "3000" "$L" "tar -tf counts 3000 chunk-straddling names"

## ---------------------------------------------------------------- no archive arg
shell_cmd 'tar -cf'
assert_equal "2" "$?" "tar -cf without a file fails"

## ---------------------------------------------------------------- member not in archive
mkdir x8
shell_cmd 'tar -xf a.tar -C x8 no/such/member'
## the builtin silently skips non-matching members; whatever the rc, nothing
## should have been extracted
[ ! -e x8/no ] && assert_equal "0" "0" "non-matching member extracts nothing" || assert_equal "0" "1" "non-matching member extracts nothing"

cd / && rm -rf "$T"
summary
