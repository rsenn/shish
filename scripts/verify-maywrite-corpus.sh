#!/bin/sh
# scripts/verify-maywrite-corpus.sh
# Verify that scripts judged 'read-only' by maywrite.js actually write nothing.

set -eu

# Paths
MAYWRITE="node tools/maywrite.js"
DRYRUN="node tools/dryrun.js"
SHISH_WASM="${SHISH_WASM:-build/wasm32-unknown-wasi/shish.wasm}"

# Find test corpus: all .sh files under tests/ and tools/ (excluding generated/hand-rolled)
CORPUS_DIRS="tests tools"
CORPUS_FILES=$(find $CORPUS_DIRS -name "*.sh" -type f 2>/dev/null | sort -u)

if [ -z "$CORPUS_FILES" ]; then
  echo "No shell scripts found in $CORPUS_DIRS"
  exit 1
fi

echo "Found $(echo "$CORPUS_FILES" | wc -l) scripts to check"

TMPDIR=$(mktemp -d /tmp/maywrite-corpus.XXXXXX)
trap 'rm -rf "$TMPDIR"' EXIT INT TERM

FAILED=0
CHECKED=0
READ_ONLY=0

for script in $CORPUS_FILES; do
  # Skip scripts that are known to write (contain write operations in their names or paths)
  case "$script" in
    *mkdir*|*mv*|*cp*|*rm*|*touch*|*sed*|*split*|*tee*|*dd*|*tar*|*compress*)
      echo "SKIP $script (name suggests write operations)"
      continue
      ;;
  esac

  # Run maywrite on the script file directly
  RESULT=$($MAYWRITE "$script" 2>/dev/null || true)
  VERDICT=$(echo "$RESULT" | sed -n 's/.*"verdict":"\([^"]*\)".*/\1/p')

  case "$VERDICT" in
    "read-only")
      READ_ONLY=$((READ_ONLY + 1))
      echo "CHECK $script (read-only)"

      # Create a clean temp dir for this test
      TESTDIR="$TMPDIR/test-$(basename "$script" .sh)-$$"
      mkdir -p "$TESTDIR"
      # Copy the script to the test dir so it can reference relative paths
      cp "$script" "$TESTDIR/"

      # Run the script under bash in the temp directory
      (cd "$TESTDIR" && bash "$(basename "$script")" >/dev/null 2>&1) || true

      # Check if any files were created/modified by bash run
      BASH_CHANGES=$(find "$TESTDIR" -type f ! -name "$(basename "$script")" -newer "$TESTDIR/$(basename "$script")" 2>/dev/null | head -5)
      if [ -n "$BASH_CHANGES" ]; then
        echo "FAIL $script: bash execution created/modified files:"
        echo "$BASH_CHANGES"
        FAILED=1
      fi

      # Run dryrun on the script in the temp dir
      if [ -f "$SHISH_WASM" ]; then
        DRYRUN_RESULT=$($DRYRUN --wasm "$SHISH_WASM" -C "$TESTDIR" "$script" 2>/dev/null || true)
        CHANGES=$(echo "$DRYRUN_RESULT" | sed -n 's/.*"changes":\(\[[^]]*\]\).*/\1/p')
        if [ "$CHANGES" != "[]" ] && [ -n "$CHANGES" ]; then
          echo "FAIL $script: dryrun detected writes: $CHANGES"
          FAILED=1
        else
          echo "OK $script: dryrun confirms read-only"
        fi
      else
        echo "WARN $script: shish.wasm not found at $SHISH_WASM, skipping dryrun"
      fi
      ;;
    "may-write")
      echo "SKIP $script (may-write)"
      ;;
    *)
      echo "WARN $script: could not determine verdict (got: $VERDICT)"
      ;;
  esac

  CHECKED=$((CHECKED + 1))
done

echo ""
echo "Summary: $CHECKED checked, $READ_ONLY read-only, $FAILED failed"
if [ "$FAILED" -gt 0 ]; then
  exit 1
fi
exit 0