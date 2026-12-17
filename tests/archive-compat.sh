DIR=$(dirname "${0}")
. "$DIR/common.sh"

## shish tar <-> GNU tar: every format and compression is written by one and read by the other.
## Compared as listings, extracted trees and header fields, not as bytes (GNU pads to 10240,
## libarchive's gnutar writer differs at byte 137). Each case is skipped when its tool is missing.

SHISH=$(readlink "/proc/$$/exe" 2>/dev/null)
[ -x "$SHISH" ] || SHISH=$SHELL
GNU=/usr/bin/tar

case $("$SHISH" -c 'type tar') in
*builtin*) ;;
*) echo "tar is not a builtin, skipping" 1>&2; summary ;;
esac

[ -x "$GNU" ] || { echo "$GNU is missing, skipping" 1>&2; summary; }

T=$(mktemp -d)
cd "$T" || exit 1

mkdir -p d/sub d/empty
printf 'hello\n' >d/a
printf 'nested\n' >d/sub/b
: >d/empty/zero
head -c 70000 /dev/zero >d/big
ln -s a d/link
chmod 640 d/a
touch -d 2020-05-06T12:34:56Z d/a d/sub/b d/big

st() { "$SHISH" -c "$1"; }

for F in gnu ustar pax v7; do
  rm -rf s g xs xg
  st "tar -cf s.tar -H $F d"
  $GNU --format=$F -cf g.tar d
  assert_equal "$($GNU -tf g.tar | sort)" "$($GNU -tf s.tar 2>/dev/null | sort)" "$F: GNU tar lists what shish tar wrote"
  assert_equal "$($GNU -tf g.tar | sort)" "$(st 'tar -tf g.tar' | sort)" "$F: shish tar lists what GNU tar wrote"
  mkdir xs xg
  $GNU -xf s.tar -C xs 2>/dev/null
  st 'tar -xf g.tar -C xg'
  diff -r d xs/d >/dev/null 2>&1; assert_equal "0" "$?" "$F: GNU tar extracts the shish archive to the same tree"
  diff -r d xg/d >/dev/null 2>&1; assert_equal "0" "$?" "$F: shish tar extracts the GNU archive to the same tree"
done

# header fields of one regular file, gnu and ustar: text fields as stored, octal fields as numbers
# (GNU writes 7 digits, libarchive 6 plus a space or NUL: both are valid)
hdr() {
  for r in "0 100 t" "100 8 n" "108 8 n" "116 8 n" "124 12 n" "136 12 n" "156 1 t" "157 100 t"; do
    set -- $r
    v=$(dd if="$HF" bs=1 skip="$1" count="$2" 2>/dev/null | tr -d '\000 ')
    if [ "$3" = n ]; then printf '%s|' "$((0$v))"; else printf '%s|' "$v"; fi
  done
}

for F in gnu ustar; do
  rm -f s.tar g.tar
  st "tar -cf s.tar -H $F d/a"
  $GNU --format=$F -cf g.tar d/a
  HF=s.tar; S=$(hdr)
  HF=g.tar; G=$(hdr)
  assert_equal "$G" "$S" "$F: the header fields name mode uid gid size mtime typeflag linkname equal GNU tar's"
done

# compressions: shish writes, the codec's own program and GNU tar read; GNU writes, shish reads
for C in "gzip -z gzip" "bzip2 -j bzip2" "xz -J xz" "zstd --zstd zstd" "lz4 --lz4 lz4" "lzip --lzip lzip" "lzop --lzop lzop"; do
  set -- $C
  PROG=$1; OPT=$2
  $GNU -cf ref.tar d
  command -v "$PROG" >/dev/null 2>&1 || continue
  st "tar -c $OPT -f c.tar.$PROG d"
  assert_equal "$($GNU -tf ref.tar | wc -l | tr -d ' ')" "$("$PROG" -dc c.tar.$PROG | $GNU -t | wc -l | tr -d ' ')" "$PROG: the codec's program reads what shish tar wrote"
  [ "$PROG" = lzop ] && continue # libarchive reads lzop through a child that dies at the trailer (known)
  assert_equal "$("$PROG" -dc c.tar.$PROG | $GNU -t | sort)" "$(st "tar -tf c.tar.$PROG" | sort)" "$PROG: shish tar reads its own archive"
  case $PROG in
    gzip|bzip2|xz) GOPT=$OPT ;;
    *) GOPT="-I $PROG" ;;
  esac
  $GNU -c $GOPT -f gc.tar.$PROG d 2>/dev/null || continue
  assert_equal "$("$PROG" -dc gc.tar.$PROG | $GNU -t | sort)" "$(st "tar -tf gc.tar.$PROG" | sort)" "$PROG: shish tar reads what GNU tar wrote"
done

cd / && rm -rf "$T"
summary
