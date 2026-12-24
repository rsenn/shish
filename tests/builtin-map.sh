DIR=$(dirname "${0}")
. "$DIR/common.sh"

## src/builtin/builtins.map, builtin_table.c and the source tree describe the same builtins
TOP=$DIR/..
MAP=$TOP/src/builtin/builtins.map
ROWS=$(sed -e '/^#/d' -e '/^[ 	]*$/d' "$MAP")

T=$(mktemp -d)
echo "$ROWS" | awk '{ n = $1; for (i = 5; i <= NF; i++) if ($i ~ /^macro=/) n = tolower(substr($i, 7)); print n }' | sort > "$T/names"
tr -c 'A-Za-z0-9_' '\n' < "$TOP/src/builtin/builtin_table.c" | sed -n -e '/^BUILTIN_CONFIG_H$/d' -e 's/^BUILTIN_//p' | tr 'A-Z' 'a-z' | sort -u > "$T/used"
names=$(cat "$T/names")

assert_equal "" "$(comm -13 "$T/names" "$T/used" | tr '\n' ' ')" "every BUILTIN_<NAME> of builtin_table.c has a line in builtins.map"
assert_equal "" "$(comm -23 "$T/names" "$T/used" | tr '\n' ' ')" "every line of builtins.map is a BUILTIN_<NAME> of builtin_table.c"

## a switch spelled wrong in an #if is silently 0 (builtin_config.h defines every real one)
(cd "$TOP/src" && grep -rhoE '\bBUILTIN_[A-Za-z0-9_]+' --include='*.c' --include='*.h' .) | sed -n -e '/^BUILTIN_H$/d' -e '/^BUILTIN_CONFIG_H$/d' -e 's/^BUILTIN_//p' | tr 'A-Z' 'a-z' | sort -u > "$T/srcused"
assert_equal "" "$(comm -13 "$T/names" "$T/srcused" | tr '\n' ' ')" "every BUILTIN_<NAME> used under src/ is a switch of builtins.map"
rm -rf "$T"

assert_equal "" "$(echo "$ROWS" | awk '{ bad = NF < 4 || NF > 6 || $3 !~ /^[mdx]$/; for (i = 5; i <= NF; i++) if ($i != "keep" && $i !~ /^macro=[A-Z0-9_]+$/) bad = 1; if (bad) print $1 }' | tr '\n' ' ')" "every map line has four to six columns, a tier of m, d or x, and only keep/macro= flags"
assert_equal "" "$(echo "$names" | uniq -d | tr '\n' ' ')" "no name occurs twice in builtins.map"

## every source (or directory, written with a trailing /) a line names exists
missing=
for f in $(echo "$ROWS" | awk '{print $2; if ($4 != "-") print $4}' | tr ',' '\n' | sort -u); do
  case $f in
  */) test -d "$TOP/src/builtin/$f" || missing="$missing $f" ;;
  *) test -f "$TOP/src/builtin/$f" || missing="$missing $f" ;;
  esac
done
assert_equal "" "$missing" "every file named in builtins.map exists"

## every builtin_*.c is named by some line, except the three that are always compiled
named=$(echo "$ROWS" | awk '{print $2; if ($4 != "-") print $4}' | tr ',' '\n' | sort -u)
unnamed=
for f in $(cd "$TOP/src/builtin" && ls builtin_*.c */builtin_*.c); do
  case $f in builtin_eager.c|builtin_error.c|builtin_search.c|builtin_table.c) continue ;; esac
  case "
$named
" in *"
$f
"*) ;; *) unnamed="$unnamed $f" ;; esac
done
assert_equal "" "$unnamed" "every builtin_*.c is named in builtins.map (or is builtin_eager/error/search/table)"

## a row guarded by #if BUILTIN_<X> must not sit inside the block of another BUILTIN_ switch
## (the tar row used to hide in BUILTIN_UNCOMPRESS's block, so BUILTIN_TAR alone left tar out of the table)
nested=$(awk '/^#[ \t]*if/ { d++; c[d] = ($0 ~ /BUILTIN_[A-Z]+/) ? $2 : ""; if (c[d] != "") for (i = 1; i < d; i++) if (c[i] != "") print $2 " inside " c[i]; next }
  /^#[ \t]*endif/ { d-- }' "$TOP/src/builtin/builtin_table.c" | tr '\n' ' ')
assert_equal "" "$nested" "no BUILTIN_<X> row of builtin_table.c is nested in another BUILTIN_<Y> block"

## the group templates (cmake/BuiltinGroups.cmake, mirrored in configure.ac) name only x-tier builtins of the map
T=$(mktemp -d)
echo "$ROWS" | awk '$3 == "x" { print $1 }' | sort -u > "$T/xtier"
for g in COREUTILS TEXTUTILS PROCPS COMPRESS ARCHIVER; do
  awk -v g="BUILTIN_GROUP_$g" '$0 ~ "^set\\(" g "( |$)" { on = 1; sub(/^set\([A-Z_]*/, "") } on { n = ($0 ~ /\)$/); gsub(/[()]/, ""); print; if (n) exit }' "$TOP/cmake/BuiltinGroups.cmake" | tr -s ' ' '\n' | sed -e '/^$/d' | sort -u > "$T/cmake.$g"
  sed -n "s/^m4_define(\[GROUP_$g\], \[\(.*\)\])\$/\1/p" "$TOP/configure.ac" | tr -s ' ' '\n' | sort -u > "$T/conf.$g"
  assert_equal "" "$(comm -23 "$T/cmake.$g" "$T/xtier" | tr '\n' ' ')" "group $g names only x-tier builtins of builtins.map"
  assert_equal "$(cat "$T/cmake.$g")" "$(cat "$T/conf.$g")" "configure.ac GROUP_$g equals the CMake group $g"
done
for g in POSIX MINIMAL; do
  sed -n "s/^m4_define(\[BASE_$g\], \[\(.*\)\])\$/\1/p" "$TOP/configure.ac" | tr -s ' ' '\n' | sort -u > "$T/conf.$g"
  sed -n '/^set(BUILTIN_BASE_POSIX$/,/)$/p' "$TOP/cmake/BuiltinGroups.cmake" | sed -e '1d' -e 's/)$//' | tr -s ' ' '\n' | sed '/^$/d' | sort -u > "$T/cmake.POSIX"
  grep -vxE 'false|kill|pwd|true' "$T/cmake.POSIX" > "$T/cmake.MINIMAL"
  assert_equal "$(cat "$T/cmake.$g")" "$(cat "$T/conf.$g")" "configure.ac BASE_$g equals the CMake base set $g"
done
rm -rf "$T"

summary
