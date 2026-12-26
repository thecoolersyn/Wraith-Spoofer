#!/bin/bash
# Checks WraithSpoofer.dylib in a small probe process: every identifier is
# swapped, while the real hardware and interface configuration on the system
# are unchanged.
set -euo pipefail

MACOS_DIR="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$MACOS_DIR/../.." && pwd)"
BUILD="$ROOT/build/tests"
SDK="$(xcrun --show-sdk-path)"

mkdir -p "$BUILD"

clang -dynamiclib -O2 -Wall -Wextra -fobjc-arc -arch arm64 -arch x86_64 \
    -mmacosx-version-min=11.0 -isysroot "$SDK" \
    -framework IOKit -framework CoreFoundation -framework Foundation -framework Metal \
    -install_name @rpath/WraithSpoofer.dylib \
    -o "$BUILD/WraithSpoofer.dylib" \
    "$MACOS_DIR/Dylib/WraithSpoofer.c" \
    "$MACOS_DIR/Dylib/WraithCookie.m" \
    "$MACOS_DIR/Dylib/WraithHardware.m"

HOST_ARCH="$(uname -m)"
clang -O2 -Wall -fobjc-arc -arch "$HOST_ARCH" -mmacosx-version-min=12.0 -isysroot "$SDK" \
    -framework Foundation -framework Metal -framework IOKit -framework CoreFoundation \
    -o "$BUILD/probe" "$MACOS_DIR/tests/probe.m"

BEFORE_MAC="$(ifconfig en0 2>/dev/null | grep ether || true)"
BEFORE_CPU="$(sysctl -n machdep.cpu.brand_string 2>/dev/null || true)"
BEFORE_MODEL="$(sysctl -n hw.model 2>/dev/null || true)"
BEFORE_MEM="$(sysctl -n hw.memsize 2>/dev/null || true)"

OUT="$(
    DYLD_INSERT_LIBRARIES="$BUILD/WraithSpoofer.dylib" \
    WRAITH_UUID=12345678-9ABC-4DEF-8123-456789ABCDEF \
    WRAITH_SERIAL=TEST123456 \
    WRAITH_MODEL=Mac15,6 \
    WRAITH_MAC=3a:11:22:33:44:55 \
    WRAITH_IF=en0 \
    WRAITH_HOSTNAME=MacBook-TEST \
    WRAITH_CPU_MODEL="Apple M3 Pro" \
    WRAITH_GPU_MODEL="AMD Radeon RX 7900 XTX" \
    WRAITH_RAM_BYTES=25769803776 \
    WRAITH_SSD_MODEL="Samsung SSD 990 PRO 2TB" \
    WRAITH_SSD_COMPANY=Samsung \
    WRAITH_SSD_SERIAL=testssdserial12345 \
    WRAITH_BATTERY_MODEL="Simplo Li-ion Battery" \
    WRAITH_BATTERY_COMPANY=Simplo \
    WRAITH_BATTERY_SERIAL=D86TESTBATTERY001 \
    "$BUILD/probe"
)"

AFTER_MAC="$(ifconfig en0 2>/dev/null | grep ether || true)"
AFTER_CPU="$(sysctl -n machdep.cpu.brand_string 2>/dev/null || true)"
AFTER_MODEL="$(sysctl -n hw.model 2>/dev/null || true)"
AFTER_MEM="$(sysctl -n hw.memsize 2>/dev/null || true)"
for label_name in "interface MAC|$BEFORE_MAC|$AFTER_MAC" "CPU brand|$BEFORE_CPU|$AFTER_CPU" "hw.model|$BEFORE_MODEL|$AFTER_MODEL" "RAM size|$BEFORE_MEM|$AFTER_MEM"; do
    IFS='|' read -r label before after <<<"$label_name"
    if [ "$before" != "$after" ]; then
        echo "FAIL: real $label changed on the system"
        echo "before: $before"
        echo "after:  $after"
        exit 1
    fi
done

expected=(
    "uuid=12345678-9ABC-4DEF-8123-456789ABCDEF"
    "serial=TEST123456"
    "search_uuid=12345678-9ABC-4DEF-8123-456789ABCDEF"
    "props_uuid=12345678-9ABC-4DEF-8123-456789ABCDEF"
    "props_serial=TEST123456"
    "raw_uuid=12345678-9ABC-4DEF-8123-456789ABCDEF"
    "hostuuid=12345678-9ABC-4DEF-8123-456789ABCDEF"
    "hostname=MacBook-TEST"
    "nodename=MacBook-TEST"
    "mac=3a:11:22:33:44:55"
    "cpu_brand=Apple M3 Pro"
    "hw_model=Mac15,6"
    "sysctl_hw_model=Mac15,6"
    "mem_bytes=25769803776"
    "sysctl_mem_bytes=25769803776"
    "ns_mem_bytes=25769803776"
)
for line in "${expected[@]}"; do
    if ! grep -qxF "$line" <<<"$OUT"; then
        echo "FAIL: expected '$line'"
        echo "--- probe output ---"
        echo "$OUT"
        exit 1
    fi
done

# Metal can be unavailable in a headless CI shell; when it is present the GPU
# name must be renamed. Real Roblox launches are checked separately by FlowTest.
if grep -q '^gpu_name=(none)' <<<"$OUT"; then
    echo "note: Metal device unavailable in this shell; GPU hook skipped here"
elif ! grep -qxF "gpu_name=AMD Radeon RX 7900 XTX" <<<"$OUT"; then
    echo "FAIL: expected gpu_name=AMD Radeon RX 7900 XTX"
    echo "--- probe output ---"
    echo "$OUT"
    exit 1
fi

if ! grep -q '^macs=.*en0:3a:11:22:33:44:55' <<<"$OUT"; then
    echo "FAIL: en0 was not spoofed in getifaddrs list"
    echo "$OUT"
    exit 1
fi

# Battery and SSD only exist on real Mac laptops; check them when present.
if grep -q '^battery_serial=(no-battery)' <<<"$OUT"; then
    echo "note: no AppleSmartBattery on this machine; battery hook skipped"
else
    for line in "battery_serial=D86TESTBATTERY001" "battery_company=Simplo" "battery_model=Simplo Li-ion Battery" "props_battery_serial=D86TESTBATTERY001"; do
        if ! grep -qxF "$line" <<<"$OUT"; then
            echo "FAIL: expected '$line'"
            echo "--- probe output ---"
            echo "$OUT"
            exit 1
        fi
    done
fi
if grep -q '^ssd_serial=(no-storage)' <<<"$OUT"; then
    echo "note: no IOEmbeddedNVMeBlockDevice on this machine; SSD hook skipped"
else
    for line in "ssd_serial=testssdserial12345" "ssd_product=Samsung SSD 990 PRO 2TB" "ssd_vendor=Samsung" "props_ssd_serial=testssdserial12345" "props_ssd_product=Samsung SSD 990 PRO 2TB"; do
        if ! grep -qxF "$line" <<<"$OUT"; then
            echo "FAIL: expected '$line'"
            echo "--- probe output ---"
            echo "$OUT"
            exit 1
        fi
    done
fi

if ! lipo -archs "$BUILD/WraithSpoofer.dylib" | grep -q 'x86_64'; then
    echo "FAIL: WraithSpoofer.dylib is not a universal binary"
    lipo -archs "$BUILD/WraithSpoofer.dylib"
    exit 1
fi

echo "INTERPOSE TESTS OK ($(lipo -archs "$BUILD/WraithSpoofer.dylib"))"
