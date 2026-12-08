#!/bin/sh
# Stage the WASIX build of shish as a Wasmer package and build the .webc.
#
#   scripts/wasmer-package.sh [-p] [-v VERSION] NAMESPACE [BUILDDIR]
#
#   -p         also publish it (wasmer publish; needs `wasmer login`)
#   -v VERSION package version, default PACKAGE_VERSION of CMakeLists.txt plus ".0"
#   NAMESPACE  the Wasmer user or organisation that owns the package
#   BUILDDIR   WASIX build tree, default build/wasix (see cfg-wasix in cfg-cmake.sh)
#
# Needs wasmer. Writes BUILDDIR/wasmer-pkg/ (wasmer.toml, shish.wasm, shish.webc).
# ---------------------------------------------------------------------------
set -e

publish=0
version=
while getopts pv: opt; do
  case $opt in
    p) publish=1 ;;
    v) version=$OPTARG ;;
    *) exit 1 ;;
  esac
done
shift $((OPTIND - 1))

ns=${1:?usage: wasmer-package.sh [-p] [-v VERSION] NAMESPACE [BUILDDIR]}
build=${2:-build/wasix}
top=$(cd "$(dirname "$0")/.." && pwd)
out=$build/wasmer-pkg

[ -f "$build/shish.wasm" ] || { echo "no $build/shish.wasm: run cfg-wasix and build it first" >&2; exit 1; }

home=https://rsenn.github.io/shish/

if [ -z "$version" ]; then
  version=$(sed -n 's/^set(PACKAGE_VERSION \([0-9.]*\))$/\1/p' "$top/CMakeLists.txt")
  case $version in *.*.*) ;; *) version=$version.0 ;; esac
fi

rm -rf "$out"
mkdir -p "$out"
cp "$build/shish.wasm" "$out/shish.wasm"
cp "$top/COPYING" "$out/"
# the registry resolves relative links against its own site, where they are dead:
#   doc/NAME.md -> the site's docs/NAME.html, any other relative link -> the file on GitHub
sed -e "s|](doc/\([^)/]*\)\.md)|](${home}docs/\1.html)|g" \
    -e "s|](\([^:)#][^:)]*\))|](https://github.com/rsenn/shish/blob/main/\1)|g" "$top/README.md" >"$out/README.md"

cat >"$out/wasmer.toml" <<EOF
[package]
name = "$ns/shish"
version = "$version"
description = "shish: a small POSIX-ish shell in C with coreutils, grep, sed, awk, find, compressors and digests built in"
license = "GPL-2.0"
license-file = "COPYING"
readme = "README.md"
repository = "https://github.com/rsenn/shish"
homepage = "$home"

[[module]]
name = "shish"
source = "shish.wasm"
abi = "wasi"

[[command]]
name = "shish"
module = "shish"
runner = "wasi"
EOF

(cd "$out" && wasmer package build --out shish.webc .)
echo "built $out/shish.webc"

if [ "$publish" = 1 ]; then
  (cd "$out" && wasmer publish)
fi
