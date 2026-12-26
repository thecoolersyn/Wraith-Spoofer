#!/bin/bash
# Rust windows-gnu linker wrapper: zig c++ supplies the MinGW runtime and import libraries.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
windows_dir="$(cd "$here/../.." && pwd)"
cache="${ZIG_GLOBAL_CACHE_DIR:-$windows_dir/build/windows/.zig-cache}"
mkdir -p "$cache"
args=()
for a in "$@"; do
    case "$a" in
        -nodefaultlibs|-lgcc|-lgcc_eh|-l:libpthread.a|-lmsvcrt|-lmingwex|-lmingw32|-Wl,-Bstatic|-Wl,-Bdynamic) ;;
        *) args+=("$a") ;;
    esac
done
exec env ZIG_GLOBAL_CACHE_DIR="$cache" ZIG_LOCAL_CACHE_DIR="$cache" \
    zig c++ -target x86_64-windows-gnu "${args[@]}"
