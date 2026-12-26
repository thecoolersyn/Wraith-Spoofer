#!/bin/sh
# Cross-check build on macOS with zig (no Windows needed):
#   1. portable logic unit tests (clang + ASan + UBSan)
#   2. static safety audit of the kernel driver sources
#   3. driver sources compiled to x64 COFF objects (DDK headers, -Wall -Wextra)
#   4. Core + CLI compiled, libwraithcore.a archived for the Rust UI, and the
#      Tauri (Rust + WebView2) WraithSpoofer.exe built with cargo -> x64 PE
#
# Windows with build.ps1 (WDK + MSVC + Rust). This script proves the same
# sources build cleanly and link from a Mac.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
cd "$here"
out="$here/build/windows"
mkdir -p "$out/obj-driver" "$out/obj-core"

export ZIG_GLOBAL_CACHE_DIR="${ZIG_GLOBAL_CACHE_DIR:-$out/.zig-cache}"
export ZIG_LOCAL_CACHE_DIR="${ZIG_LOCAL_CACHE_DIR:-$out/.zig-cache}"
mkdir -p "$ZIG_GLOBAL_CACHE_DIR"

echo "== 1/4 host logic tests"
./Tests/host/run_tests.sh

echo "== 2/4 driver source audit"
python3 Tests/audit_driver.py

echo "== 3/4 kernel payload compile check (x64 COFF, DDK headers)"
zig_lib=$(zig env 2>/dev/null | sed -n 's/.*\.lib_dir = "\(.*\)".*/\1/p')
if [ -z "$zig_lib" ] || [ ! -d "$zig_lib" ]; then
    echo "could not locate zig lib dir" >&2
    exit 1
fi
ddk="$zig_lib/libc/include/any-windows-any/ddk"
for f in wraith_hook wraith_smbios wraith_storage wraith_nic wraith_payload; do
    zig cc -target x86_64-windows-gnu -std=c11 -O1 -Wall -Wextra -Wno-unused-parameter \
        -I "$ddk" -I shared -I Driver -c "Driver/$f.c" -o "$out/obj-driver/$f.o"
done
zig cc -target x86_64-windows-gnu -std=c11 -O1 -Wall -Wextra -Wno-unused-parameter -fno-builtin \
    -I "$ddk" -I shared -c shared/wraith_logic.c -o "$out/obj-driver/wraith_logic.o"
echo "    payload sources: 6 objects OK"

echo "== 4/4 core, wraithctl.exe and WraithSpoofer.exe (Tauri UI)"
zig cc -target x86_64-windows-gnu -std=c11 -O1 -Wall -Wextra -I shared -c shared/wraith_logic.c -o "$out/obj-core/wraith_logic.o"
core_names="json paths catalog machine_info system_spoof real_phases roblox accounts state flow byovd capi"
for f in $core_names; do
    zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
        -I shared -I Core -c "Core/$f.cpp" -o "$out/obj-core/$f.o"
done
zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
    -I shared -I Core -c Ctl/main.cpp -o "$out/obj-core/ctl_main.o"

core_objs=""
for f in $core_names wraith_logic; do
    core_objs="$core_objs $out/obj-core/$f.o"
done
ctl_objs=""
for f in json paths catalog machine_info system_spoof real_phases roblox accounts state flow byovd wraith_logic; do
    ctl_objs="$ctl_objs $out/obj-core/$f.o"
done
libs="-lwinhttp -lbcrypt -lcrypt32 -ladvapi32 -lsetupapi -lshell32 -lole32 -loleaut32 -lwbemuuid -luser32 -lgdi32 -liphlpapi -lws2_32"

# Static library linked into the Rust UI (Ui/build.rs -> cargo:rustc-link-lib=static=wraithcore).
rm -f "$out/libwraithcore.a"
# shellcheck disable=SC2086
zig ar rcs "$out/libwraithcore.a" $core_objs
# shellcheck disable=SC2086
zig c++ -target x86_64-windows-gnu -O1 -o "$out/wraithctl.exe" "$out/obj-core/ctl_main.o" $ctl_objs $libs

if ! command -v cargo >/dev/null 2>&1; then
    echo "cargo (Rust) is required to build the Tauri UI" >&2
    exit 1
fi
sysroot=$(rustc --print sysroot)
if ! ls "$sysroot/lib/rustlib/x86_64-pc-windows-gnu/lib"/libstd-*.rlib >/dev/null 2>&1; then
    echo "missing Rust target x86_64-pc-windows-gnu; run: rustup target add x86_64-pc-windows-gnu" >&2
    exit 1
fi

export PATH="$here/Ui/tools/bin:$PATH"
export CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER="$here/Ui/tools/zig-linker.sh"
export RC_x86_64_pc_windows_gnu="$here/Ui/tools/zig-windres.sh"
export CARGO_TARGET_DIR="$out/tauri-target"
cargo build --release --target x86_64-pc-windows-gnu --manifest-path "$here/Ui/Cargo.toml"
cp "$CARGO_TARGET_DIR/x86_64-pc-windows-gnu/release/WraithSpoofer.exe" "$out/WraithSpoofer.exe"

# windows-gnu links WebView2Loader dynamically; ship the loader next to the exe.
loader=$(find "$CARGO_TARGET_DIR" -path "*webview2-com-sys*/out/x64/WebView2Loader.dll" 2>/dev/null | head -n 1 || true)
if [ -z "$loader" ]; then
    loader=$(find "$HOME/.cargo/registry/src" -path "*webview2-com-sys-*/x64/WebView2Loader.dll" 2>/dev/null | head -n 1 || true)
fi
if [ -n "$loader" ]; then
    cp "$loader" "$out/WebView2Loader.dll"
else
    echo "warning: WebView2Loader.dll not found next to the cargo build; copy it beside WraithSpoofer.exe" >&2
fi

mkdir -p "$out/drivers"
cp Resources/drivers/iQVW64.SYS "$out/drivers/"
cp Resources/drivers/HyperionSpoofer-Driver.sys "$out/drivers/"

ls -la "$out/WraithSpoofer.exe" "$out/wraithctl.exe"
if [ -f "$out/WebView2Loader.dll" ]; then ls -la "$out/WebView2Loader.dll"; fi
echo "cross-check build done -> $out (WraithPayload.sys is built on Windows by build.ps1)"
