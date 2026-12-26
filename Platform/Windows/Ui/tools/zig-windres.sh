#!/bin/bash
# windres replacement for embed-resource on macOS: wraps `zig rc`.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
windows_dir="$(cd "$here/../.." && pwd)"
cache="${ZIG_GLOBAL_CACHE_DIR:-$windows_dir/build/windows/.zig-cache}"
mkdir -p "$cache"

# embed-resource probes the compiler with "-V /?" and expects a GNU windres banner.
for a in "$@"; do
    if [ "$a" = "-V" ]; then
        echo "GNU windres (zig rc wrapper)"
        exit 0
    fi
done

input=""
output=""
includes=()
while [ $# -gt 0 ]; do
    case "$1" in
        --input) input="$2"; shift 2 ;;
        --output) output="$2"; shift 2 ;;
        --include-dir|-I) includes+=("/i" "$2"); shift 2 ;;
        -D) shift 2 ;;
        --output-format=coff|--output-format) shift ;;
        *) shift ;;
    esac
done
if [ -z "$input" ] || [ -z "$output" ]; then
    echo "zig-windres: missing input or output" >&2
    exit 1
fi
exec env ZIG_GLOBAL_CACHE_DIR="$cache" ZIG_LOCAL_CACHE_DIR="$cache" \
    zig rc /nologo /:output-format coff /:target X64 /fo "$output" "${includes[@]}" "/i" "$PWD" -- "$input"
