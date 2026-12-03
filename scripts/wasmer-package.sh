#!/bin/sh
# Stage the WASIX build of shish as a Wasmer package and build the .webc.
#
#   scripts/wasmer-package.sh [-p] NAMESPACE [BUILDDIR]
#
#   -p         also publish it (wasmer publish; needs `wasmer login`)
#   NAMESPACE  the Wasmer user or organisation that owns the package
#   BUILDDIR   WASIX build tree, default build/wasix (see cfg-wasix in cfg-cmake.sh)
#
# Needs wasmer. Writes BUILDDIR/wasmer-pkg/ (wasmer.toml, shish.wasm, shish.webc).
# ---------------------------------------------------------------------------
set -e

publish=0
if [ "$1" = -p ]; then
  publish=1
  shift
fi

ns=${1:?usage: wasmer-package.sh [-p] NAMESPACE [BUILDDIR]}
build=${2:-build/wasix}
top=$(cd "$(dirname "$0")/.." && pwd)
out=$build/wasmer-pkg

[ -f "$build/shish" ] || { echo "no $build/shish: run cfg-wasix and build it first" >&2; exit 1; }

version=$(sed -n 's/^set(PACKAGE_VERSION \([0-9.]*\))$/\1/p' "$top/CMakeLists.txt")
case $version in *.*.*) ;; *) version=$version.0 ;; esac

rm -rf "$out"
mkdir -p "$out"
cp "$build/shish" "$out/shish.wasm"
cp "$top/README.md" "$top/COPYING" "$out/"

cat >"$out/wasmer.toml" <<EOF
[package]
name = "$ns/shish"
version = "$version"
description = "shish: a small POSIX-ish shell in C with coreutils, grep, sed, awk, find, compressors and digests built in"
license = "GPL-2.0"
license-file = "COPYING"
readme = "README.md"
repository = "https://github.com/rsenn/shish"
homepage = "https://rsenn.github.io/shish/"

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
