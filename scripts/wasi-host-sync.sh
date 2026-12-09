#!/bin/sh
# wasi-host-sync.sh - keep a copy of web/wasi-host.js byte-identical to shish's.
#
# usage: wasi-host-sync.sh check|sync COPY [SHISH_DIR]
#   check  exit 0 when COPY equals SHISH_DIR/web/wasi-host.js, else 1 and print the sync command
#   sync   copy it over COPY
# SHISH_DIR defaults to ../shish (relative to the current directory).
# Utilities: cmp, cp (POSIX only).

mode=$1 copy=$2 src=${3:-../shish}/web/wasi-host.js

if [ $# -lt 2 ] || [ ! -f "$src" ]; then
  printf 'usage: %s check|sync COPY [SHISH_DIR]  (source %s)\n' "$0" "$src" >&2
  exit 2
fi

case $mode in
  check)
    if cmp -s "$src" "$copy"; then
      exit 0
    fi
    printf '%s differs from %s, run: %s sync %s %s\n' "$copy" "$src" "$0" "$copy" "${3:-../shish}" >&2
    exit 1
    ;;
  sync)
    cp "$src" "$copy" && printf 'copied %s -> %s\n' "$src" "$copy"
    ;;
  *)
    printf 'unknown mode %s\n' "$mode" >&2
    exit 2
    ;;
esac
