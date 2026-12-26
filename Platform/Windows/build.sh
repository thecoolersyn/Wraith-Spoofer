#!/bin/sh
# Cross-check build on macOS with zig (no Windows needed):
#   1. portable logic unit tests (clang + ASan + UBSan)
#   2. static safety audit of the kernel driver sources
#   3. driver sources compiled to x64 COFF objects (DDK headers, -Wall -Wextra)
#   4. WraithSpoofer.exe (GUI, with App/app.rc icon + manifest) and wraithctl.exe
#      linked as Windows x64 PEs
#
# Windows with build.ps1 (WDK + MSVC). This script proves the same sources build
# cleanly and links from a Mac.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
cd "$here"
out="$here/build/windows"
mkdir -p "$out/obj-driver" "$out/obj-core" "$out/obj-app"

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

echo "== 4/4 WraithSpoofer.exe + wraithctl.exe"
zig cc -target x86_64-windows-gnu -std=c11 -O1 -Wall -Wextra -I shared -c shared/wraith_logic.c -o "$out/obj-core/wraith_logic.o"
for f in json paths catalog machine_info system_spoof real_phases roblox accounts state flow byovd; do
    zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
        -I shared -I Core -c "Core/$f.cpp" -o "$out/obj-core/$f.o"
done
for f in ui app main; do
    zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
        -I shared -I Core -I App -c "App/$f.cpp" -o "$out/obj-app/$f.o"
done
zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
    -I shared -I Core -I App -c App/canvas.cpp -o "$out/obj-app/canvas.o"
zig c++ -target x86_64-windows-gnu -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
    -I shared -I Core -c Ctl/main.cpp -o "$out/obj-core/ctl_main.o"

core_objs="$out/obj-core/json.o $out/obj-core/paths.o $out/obj-core/catalog.o $out/obj-core/machine_info.o"
core_objs="$core_objs $out/obj-core/system_spoof.o $out/obj-core/real_phases.o $out/obj-core/roblox.o"
core_objs="$core_objs $out/obj-core/accounts.o $out/obj-core/state.o $out/obj-core/flow.o $out/obj-core/byovd.o $out/obj-core/wraith_logic.o"
libs="-lwinhttp -lbcrypt -lcrypt32 -ladvapi32 -lsetupapi -lshell32 -lole32 -loleaut32 -lwbemuuid -luser32 -lgdi32 -liphlpapi -lws2_32"

# Icon, version info and the requireAdministrator manifest from App/app.rc.
res_args=""
if zig rc --help >/dev/null 2>&1; then
    sed 's#\\\\#/#g; s#"\.\./Resources/#"../../Resources/#' App/app.rc > "$out/app.rc"
    if zig rc /nologo /i App /fo "$out/app.res" "$out/app.rc" >/dev/null 2>&1; then
        res_args="$out/app.res"
    else
        echo "zig rc could not compile App/app.rc; building without manifest"
    fi
fi

# shellcheck disable=SC2086
zig c++ -target x86_64-windows-gnu -O1 -o "$out/wraithctl.exe" "$out/obj-core/ctl_main.o" $core_objs $libs
# shellcheck disable=SC2086
zig c++ -target x86_64-windows-gnu -O1 -o "$out/WraithSpoofer.exe" \
    "$out/obj-app/ui.o" "$out/obj-app/app.o" "$out/obj-app/main.o" "$out/obj-app/canvas.o" $core_objs \
    $res_args -Wl,--subsystem,windows -lgdiplus -ldwmapi $libs

mkdir -p "$out/drivers"
cp Resources/drivers/iQVW64.SYS "$out/drivers/"
cp Resources/drivers/HyperionSpoofer-Driver.sys "$out/drivers/"

ls -la "$out/WraithSpoofer.exe" "$out/wraithctl.exe"
echo "cross-check build done -> $out (WraithPayload.sys is built on Windows by build.ps1)"
