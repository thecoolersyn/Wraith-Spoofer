#!/bin/sh
# Host-side tests for the portable Wraith spoof logic.
# Runs on macOS / Linux with clang (ASan + UBSan) and on Windows under MSYS.
# Usage: Tests/host/run_tests.sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out="${TMPDIR:-/tmp}/wraith-host-tests"
mkdir -p "$out"

cc_bin="${CC:-clang}"
if ! command -v "$cc_bin" >/dev/null 2>&1; then
    cc_bin=cc
fi

echo "== building host logic tests ($cc_bin, ASan + UBSan)"
"$cc_bin" -std=c99 -O1 -g -Wall -Wextra -Werror -Wpedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I "$root/shared" \
    "$root/shared/wraith_logic.c" \
    "$here/test_logic.c" \
    -o "$out/test_logic"

echo "== running"
"$out/test_logic"
