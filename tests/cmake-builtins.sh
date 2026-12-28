DIR=$(dirname "${0}")
. "$DIR/common.sh"

## Which builtins the CMake build enables (cmake/Builtins.cmake): the
## switches -DBUILTIN_<NAME>=ON|OFF and -DBUILTINS=all must be
## permanent, i.e. survive a later configure of the same build directory
## (cmake starts one by itself whenever a CMake file changes).
## Configures a tiny project that includes the real Builtins.cmake and
## reads the generated builtin_config.h.

CMAKE=$(command -v cmake)

if [ -z "$CMAKE" ]; then
  echo "cmake not found, skipping" 1>&2
  summary
fi

SRC=$(cd "$DIR/.." && pwd)
TESTDIR=$(mktemp -d)
cd "$TESTDIR" || exit 1

cat > CMakeLists.txt <<EOT
cmake_minimum_required(VERSION 3.10)
project(h C)
include($SRC/cmake/Functions.cmake)
include($SRC/cmake/Builtins.cmake)
configure_shish_builtins()
EOT

## configure <builddir> [cmake args...]
configure() {
  D=$1
  shift
  "$CMAKE" -S . -B "$D" "$@" >"$D.log" 2>&1
}

## state <builddir> <NAME>: 1 or 0, as the build would see it
state() {
  sed -n "s/^#define BUILTIN_$2 //p" "$1/src/builtin_config.h"
}

## everything, and it stays that way
configure all -DBUILTINS=all
assert_equal "1 1 1" "$(state all CAT) $(state all RM) $(state all UNAME)" \
  "-DBUILTINS=all enables the extra builtins"
configure all
assert_equal "1 1 1" "$(state all CAT) $(state all RM) $(state all UNAME)" \
  "a later configure without the flag keeps BUILTINS=all"
configure all -DBUILTINS=
assert_equal "0 0 0" "$(state all CAT) $(state all RM) $(state all UNAME)" \
  "-DBUILTINS= turns it off again"

## an explicit BUILTIN_<NAME> wins over BUILTINS=all, and stays
configure mix -DBUILTINS=all -DBUILTIN_CAT=OFF
assert_equal "0 1" "$(state mix CAT) $(state mix LS)" \
  "-DBUILTIN_CAT=OFF beats -DBUILTINS=all"
configure mix
assert_equal "0 1" "$(state mix CAT) $(state mix LS)" \
  "both choices survive a later configure"

## one builtin, no ALL: on, and permanent
configure one -DBUILTIN_LS=ON
assert_equal "1 0" "$(state one LS) $(state one CAT)" \
  "-DBUILTIN_LS=ON enables just that builtin"
configure one
assert_equal "1 0" "$(state one LS) $(state one CAT)" \
  "-DBUILTIN_LS=ON survives a later configure"
configure one -DBUILTIN_LS=OFF
assert_equal "0" "$(state one LS)" "-DBUILTIN_LS=OFF turns it off again"

## defaults are recomputed, not frozen: enabled by default stays enabled,
## an extra stays off, and neither becomes sticky
configure def
assert_equal "1 0" "$(state def PRINTF) $(state def CAT)" \
  "with no flags: the default builtins, not the extra ones"
configure def -DBUILTINS=all
configure def -DBUILTINS=
assert_equal "0" "$(state def CAT)" \
  "extras are off again after ALL was switched on and off"

## a build directory written by the old scheme cached its computed answers
## (BUILTIN_CAT=ON here, next to the BUILD_BUILTIN_* entries every configure
## writes); those were never choices and must not stick
configure legacy -DBUILD_BUILTIN_ALIAS:INTERNAL=1 -DBUILTIN_CAT:BOOL=ON
assert_equal "0" "$(state legacy CAT)" \
  "a BUILTIN_<NAME> cached by the old scheme is dropped once"

## group templates (cmake/BuiltinGroups.cmake): additive, ALL wins, harness = three groups
configure grp -DBUILTINS=textutils
assert_equal "1 1 0 0" "$(state grp SED) $(state grp AWK) $(state grp CAT) $(state grp PS)" \
  "-DBUILTINS=textutils enables awk/grep/sed and nothing else"
configure grp -DBUILTINS='textutils;procps'
assert_equal "1 1 1" "$(state grp SED) $(state grp PS) $(state grp SKILL)" \
  "groups are additive"
configure grp
assert_equal "1 1" "$(state grp SED) $(state grp PS)" "BUILTINS survives a later configure"
configure har -DBUILTINS=harness
assert_equal "1 1 1 0 0 1 0 0" "$(state har CAT) $(state har SED) $(state har PS) $(state har TAR) $(state har COMPRESS) $(state har DIGEST) $(state har PUSHD) $(state har FETCH)" \
  "-DBUILTINS=harness is coreutils+textutils+procps+digest and leaves out tar, compress, pushd, fetch"
configure cmp -DBUILTINS='compress archiver'
assert_equal "1 1 1 0" "$(state cmp COMPRESS) $(state cmp UNCOMPRESS) $(state cmp TAR) $(state cmp CAT)" \
  "compression and archiver are independent of harness"
configure grpall -DBUILTINS=all,textutils
assert_equal "1 1" "$(state grpall DIGEST) $(state grpall CAT)" ""all" wins over a group"
configure grpoff -DBUILTINS=coreutils -DBUILTIN_CAT=OFF
assert_equal "0 1" "$(state grpoff CAT) $(state grpoff LS)" "-DBUILTIN_CAT=OFF beats a group switch"

## base sets replace the default tiers
configure px -DBUILTINS=posix
assert_equal "1 1 1 0 0 0" "$(state px CD) $(state px KILL) $(state px TRUE) $(state px ECHO) $(state px PRINTF) $(state px HISTORY)" \
  "-DBUILTINS=posix enables the POSIX shell builtins only"
configure mi -DBUILTINS=minimal
assert_equal "1 0 0 0 0" "$(state mi CD) $(state mi KILL) $(state mi PWD) $(state mi TRUE) $(state mi ECHO)" \
  "-DBUILTINS=minimal leaves out the builtins that are a program in /bin"
configure mi -DBUILTIN_ECHO=ON -DBUILTINS=minimal,textutils
assert_equal "1 1 0" "$(state mi ECHO) $(state mi SED) $(state mi KILL)" \
  "BUILTIN_<NAME> and groups add to a base set"

## ENABLE_BUILTINS / DISABLE_BUILTINS: names and groups, applied once, the switches stay
configure ls -DENABLE_BUILTINS='cat,textutils' -DDISABLE_BUILTINS='awk echo'
assert_equal "1 1 0 0" "$(state ls CAT) $(state ls SED) $(state ls AWK) $(state ls ECHO)" \
  "ENABLE_BUILTINS and DISABLE_BUILTINS take names and groups, disabling wins"
configure ls
assert_equal "1 0" "$(state ls SED) $(state ls ECHO)" "the switches they set survive a later configure"
assert_equal 0 "$(grep -cE '^(ENABLE|DISABLE)_BUILTINS:' ls/CMakeCache.txt)" "the lists themselves are not cached"
configure ls -DENABLE_BUILTINS=echo
assert_equal "1 1" "$(state ls ECHO) $(state ls SED)" "a later list changes only what it names"
configure bad -DENABLE_BUILTINS=nosuch
assert_equal 1 "$(grep -c 'neither a builtin nor a group' bad.log)" "an unknown name is an error"

## "+name" and "-name" inside one list
configure pm '-DENABLE_BUILTINS=+harness +posix -cat -compress -archiver'
assert_equal "0 1 1 0 0" "$(state pm CAT) $(state pm SED) $(state pm CD) $(state pm TAR) $(state pm COMPRESS)" \
  "+group enables and -name or -group disables, left to right"
configure pm -DENABLE_BUILTINS=-textutils,+awk
assert_equal "1 0" "$(state pm AWK) $(state pm SED)" "a later entry wins"

## a word that names no set is an error, an old switch is warned about and dropped
configure badset -DBUILTINS=nosuch
assert_equal 1 "$(grep -c 'is not a builtin set' badset.log)" "an unknown BUILTINS word is an error"
configure old -DENABLE_TEXTUTILS_BUILTINS:BOOL=ON
assert_equal "0 1 0" "$(state old SED) $(grep -c 'is gone and ignored' old.log) $(grep -c '^ENABLE_TEXTUTILS_BUILTINS:' old/CMakeCache.txt)" \
  "a cached ENABLE_<SET>_BUILTINS warns once and leaves the cache"

cd / && rm -rf "$TESTDIR"

summary
