#!/bin/bash
# Builds the universal macOS app (arm64 + x86_64) into
# Platform/MacOS/Wraith Spoofer.app.
set -euo pipefail

MACOS_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$MACOS_DIR/../.." && pwd)"
BUILD="$ROOT/build/macos"
APP="$MACOS_DIR/Wraith Spoofer.app"
SDK="$(xcrun --show-sdk-path)"
ARCHS=(arm64 x86_64)

mkdir -p "$BUILD/module-cache-arm64" "$BUILD/module-cache-x86_64"

echo "Building WraithSpoofer.dylib (universal: arm64 + x86_64)…"
for ARCH in "${ARCHS[@]}"; do
    clang -dynamiclib -O2 -Wall -Wextra -fobjc-arc \
        -arch "$ARCH" -mmacosx-version-min=11.0 -isysroot "$SDK" \
        -framework IOKit -framework CoreFoundation -framework Foundation -framework Metal \
        -install_name @rpath/WraithSpoofer.dylib \
        -o "$BUILD/WraithSpoofer-${ARCH}.dylib" \
        "$MACOS_DIR/Dylib/WraithSpoofer.c" "$MACOS_DIR/Dylib/WraithCookie.m" \
        "$MACOS_DIR/Dylib/WraithHardware.m"
done
lipo -create \
    "$BUILD/WraithSpoofer-arm64.dylib" \
    "$BUILD/WraithSpoofer-x86_64.dylib" \
    -output "$BUILD/WraithSpoofer.dylib"
codesign --force --sign - "$BUILD/WraithSpoofer.dylib" >/dev/null

echo "Assembling Wraith Spoofer.app…"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$MACOS_DIR/Info.plist" "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"
cp "$BUILD/WraithSpoofer.dylib" "$APP/Contents/Resources/WraithSpoofer.dylib"
if [ -f "$MACOS_DIR/Resources/AppIcon.icns" ]; then
    cp "$MACOS_DIR/Resources/AppIcon.icns" "$APP/Contents/Resources/AppIcon.icns"
fi
if [ -f "$MACOS_DIR/Resources/WraithMark.png" ]; then
    cp "$MACOS_DIR/Resources/WraithMark.png" "$APP/Contents/Resources/WraithMark.png"
fi

for ARCH in "${ARCHS[@]}"; do
    echo "Compiling WraithSpoofer ($ARCH)…"
    swiftc -O -swift-version 5 -parse-as-library -disable-sandbox \
        -target "${ARCH}-apple-macos14.0" -sdk "$SDK" \
        -module-cache-path "$BUILD/module-cache-${ARCH}" \
        -framework SwiftUI -framework AppKit -framework Combine \
        -framework IOKit -framework SystemConfiguration -framework Security \
        -framework UniformTypeIdentifiers -framework WebKit \
        -o "$BUILD/WraithSpoofer-$ARCH" \
        "$MACOS_DIR"/Sources/*.swift
done

echo "Creating universal executable…"
lipo -create \
    "$BUILD/WraithSpoofer-arm64" \
    "$BUILD/WraithSpoofer-x86_64" \
    -output "$APP/Contents/MacOS/WraithSpoofer"

echo "App executable: $(lipo -archs "$APP/Contents/MacOS/WraithSpoofer")"
echo "Spoofer dylib:  $(lipo -archs "$APP/Contents/Resources/WraithSpoofer.dylib")"

codesign --force --sign - "$APP" >/dev/null
echo "Built $APP"
