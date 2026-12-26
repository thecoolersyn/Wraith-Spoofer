#!/bin/sh
# QEMU Windows sandbox helper for macOS.
#
# Wraith's driver is x64, so this boots an x86_64 Windows guest. On an Apple
# Silicon Mac QEMU runs x86_64 guests with software emulation (TCG: slow, the
# Windows installer takes a while). On an Intel Mac it uses hardware
# virtualisation (HVF). For day-to-day testing the Hyper-V script
# (Tests/scripts/sandbox.ps1) on a Windows PC is much faster.
#
#   Tests/qemu-vm.sh create   <name> <windows.iso>   make ~/WraithVMs/<name> and boot the installer
#   Tests/qemu-vm.sh start    <name> [--share <dir>] [--iso <file>] [--boot-menu]
#   Tests/qemu-vm.sh snapshot <name> <label>         save the current disk state under a label
#   Tests/qemu-vm.sh restore  <name> <label>         roll the disk back to that state
#   Tests/qemu-vm.sh list     <name>                 list snapshots
#   Tests/qemu-vm.sh delete   <name>                 delete the VM folder
#
# Every "start" runs with -snapshot: writes during the session are thrown away
# on shutdown, so a driver test can never damage the installed Windows. Copy
# build\bin\* from a Windows build (wraithctl.exe, WraithPayload.sys, drivers\,
# WraithSpoofer.exe) into a shared folder and attach it with --share (it is
# turned into an ISO with hdiutil and shows up as a CD drive in Windows, D:\ for
# example). The macOS cross-build in build\windows\ has no WraithPayload.sys.
set -eu

QEMU=${QEMU:-qemu-system-x86_64}
QEMU_IMG=${QEMU_IMG:-qemu-img}
VMDIR=${WRAITH_VM_DIR:-$HOME/WraithVMs}

usage() {
    sed -n '2,26p' "$0" | sed 's/^# \{0,1\}//'
    exit 1
}

need_qemu() {
    if ! command -v "$QEMU" >/dev/null 2>&1; then
        echo "qemu-system-x86_64 not found (brew install qemu)" >&2
        exit 1
    fi
}

accel_for_host() {
    if [ "$(uname -m)" = "arm64" ]; then
        echo "tcg,thread=multi"
    else
        echo "hvf"
    fi
}

cmd=${1:-}
name=${2:-}
[ -n "$cmd" ] && [ -n "$name" ] || usage
dir="$VMDIR/$name"
disk="$dir/disk.qcow2"

case "$cmd" in
create)
    iso=${3:-}
    [ -n "$iso" ] || usage
    [ -f "$iso" ] || { echo "ISO not found: $iso" >&2; exit 1; }
    need_qemu
    mkdir -p "$dir"
    [ -f "$disk" ] || "$QEMU_IMG" create -f qcow2 "$disk" 64G
    echo "$iso" > "$dir/install.iso"
    echo "disk created: $disk"
    echo "starting the installer (this is slow under TCG on Apple Silicon) - install Windows, create a local admin, shut down"
    exec "$0" start "$name" --iso "$iso" --boot-menu
    ;;
start)
    need_qemu
    [ -f "$disk" ] || { echo "No VM '$name' - run: $0 create $name <windows.iso>" >&2; exit 1; }
    shift 2
    accel=$(accel_for_host)
    boot_args=""
    while [ $# -gt 0 ]; do
        case "$1" in
        --share)
            share_dir=$2
            shift 2
            [ -d "$share_dir" ] || { echo "share folder not found: $share_dir" >&2; exit 1; }
            rm -f "$dir/share.iso"
            hdiutil makehybrid -quiet -iso -joliet -default-volume-name WRAITH -o "$dir/share.iso" "$share_dir"
            echo "shared folder packed as $dir/share.iso (WRAITH CD drive inside Windows)"
            ;;
        --iso)
            iso=$2
            shift 2
            rm -f "$dir/extra.iso"
            ln -sf "$iso" "$dir/extra.iso" 2>/dev/null || cp "$iso" "$dir/extra.iso"
            boot_args="-boot order=d"
            ;;
        --boot-menu)
            boot_args="-boot menu=on"
            shift 1
            ;;
        *)
            shift 1
            ;;
        esac
    done
    iso_args=""
    if [ -f "$dir/extra.iso" ]; then
        iso_args="-drive file=$dir/extra.iso,if=none,id=cd0,media=cdrom,readonly=on -device ide-cd,drive=cd0,bus=ahci.1"
    elif [ -f "$dir/install.iso" ] && [ -f "$(cat "$dir/install.iso" 2>/dev/null || echo /nonexistent)" ]; then
        iso_args="-drive file=$(cat "$dir/install.iso"),if=none,id=cd0,media=cdrom,readonly=on -device ide-cd,drive=cd0,bus=ahci.1"
    fi
    share_args=""
    if [ -f "$dir/share.iso" ]; then
        share_args="-drive file=$dir/share.iso,if=none,id=cd1,media=cdrom,readonly=on -device ide-cd,drive=cd1,bus=ahci.2"
    fi
    echo "booting $name with accel=$accel (disk is read-only for this session: -snapshot)"
    # shellcheck disable=SC2086
    exec "$QEMU" \
        -name "Wraith-$name" \
        -machine "q35,accel=$accel" \
        -cpu max -smp 4 -m 6144 \
        -drive "file=$disk,if=none,id=hd0,format=qcow2" \
        -device ahci,id=ahci \
        -device ide-hd,drive=hd0,bus=ahci.0 \
        $iso_args $share_args \
        -nic user,model=e1000 \
        -display default \
        $boot_args \
        -snapshot
    ;;
snapshot)
    label=${3:-}
    [ -n "$label" ] || usage
    "$QEMU_IMG" snapshot -c "$label" "$disk"
    echo "snapshot '$label' saved"
    ;;
restore)
    label=${3:-}
    [ -n "$label" ] || usage
    "$QEMU_IMG" snapshot -a "$label" "$disk"
    echo "disk rolled back to '$label'"
    ;;
list)
    "$QEMU_IMG" snapshot -l "$disk"
    ;;
delete)
    rm -rf "$dir"
    echo "deleted $dir"
    ;;
*)
    usage
    ;;
esac
