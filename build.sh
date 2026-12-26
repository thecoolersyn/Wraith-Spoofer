#!/bin/bash
# Build entrypoint for Wraith Spoofer (macOS and Windows).
#   ./build.sh            builds the macOS app
#   ./build.sh windows    cross-checks/builds the Windows sources
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
TARGET="${1:-macos}"
if [ $# -gt 0 ]; then
    shift
fi
case "$TARGET" in
    macos|mac)
        exec "$ROOT/Platform/MacOS/build.sh" "$@"
        ;;
    windows|win)
        exec "$ROOT/Platform/Windows/build.sh" "$@"
        ;;
    *)
        echo "Usage: ./build.sh [macos|windows]" >&2
        exit 1
        ;;
esac
