<p align="center">
  <img src="Platform/MacOS/Resources/WraithIcon.png" width="112" alt="Wraith Spoofer app icon">
</p>

<h1 align="center">Wraith Spoofer</h1>

<p align="center">A macOS and Windows app that gives Roblox a new machine identity for each session — without touching your real hardware or drivers.</p>

<p align="center">
  <img src="Platform/MacOS/Resources/preview-spoof.png" width="740" alt="Wraith Spoofer Spoof tab">
</p>

## What it does

- **Spoof** — click **Start Spoof**, confirm the warning, then hold **Spoof Now** for 3 seconds to force-close Roblox and apply a new identity. Launch Roblox right from the success panel — it asks which saved account to open as (or launch without one) — or press **Revert** to put everything back.
- **Clean Roblox traces** — optional switch that backs up and clears Roblox's local data so Roblox doesn't recognise the old profile. It's restored when you Revert.
- **Hard restart** — a spoof ends after a restart; the app restores your real values (and any saved Roblox data) the next time you open it.
- **Accounts** — add accounts with **Import Cookie** or **Browser Login**. **Join** opens Roblox's home screen already signed in, with the active spoof when one is on. No game link needed.
- **Customize Value** — edit the MAC address, Machine GUID, serial number, hostname, model and all component serial numbers.
- **HWID spoof on both platforms** — serials, SMBIOS (system, board, BIOS, CPU, RAM), Machine GUID/UUID, MAC address, hostname, storage and battery identifiers (plus GPU and RAM details with Advanced Settings on Mac, kernel SMBIOS/disk/NIC hooks and registry/WMI values on Windows).
- **Encrypted saved logins** — account cookies are encrypted at rest: Windows DPAPI on Windows, AES-256-GCM with a per-user key (`accounts.key`, mode 0600) on macOS.

### Advanced Settings

By default Wraith Spoofer only spoofs the machine identity and serial numbers. Turn on **Enable Advanced Settings** in Customize Value to also customize the CPU and GPU models/companies, RAM company, model and size, and SSD and battery details. Hover the **(?)** beside the toggle for a small tooltip: *“Enabling these values may break your game rendering.”* Battery fields are hidden and skipped on machines without a battery, such as a Mac mini or a desktop PC.

<p align="center">
  <img src="Platform/MacOS/Resources/preview-customize.png" width="520" alt="Customize Value sheet">
</p>

## Windows

The Windows version lives in [`Platform/Windows`](Platform/Windows/README.md) and has the same Spoof and Accounts flow, including **Enable Advanced Settings** (off by default), serial-number-only basic spoofing, and battery detection that skips battery fields when no battery is present. It uses a kernel payload loaded through the signed `iQVW64.SYS` driver and a native **Tauri 2 (Rust + WebView2)** UI with crisp DirectWrite text and vector SVG icons — no more custom GDI+ canvas — plus its CLI. Build it on Windows with:

```powershell
cd Platform\Windows
.\build.ps1 -RunTests
```

On macOS you can cross-check the Windows sources with `./build.sh windows` (requires `zig` and Rust with the `x86_64-pc-windows-gnu` target). The Windows folder is GPL-3.0 — see its README and NOTICE.

## Build

Requires macOS 14 or later and Xcode Command Line Tools.

```sh
./build.sh            # macOS app
./build.sh windows    # Windows cross-check on macOS (optional)
```

The universal Mac app (Apple Silicon + Intel) is built at `Platform/MacOS/Wraith Spoofer.app`.

## Files

- `Platform/MacOS` — SwiftUI app, injected dylib and build script
- `Platform/Windows` — Windows app (Tauri/Rust UI in `Ui/`), kernel payload, CLI and build scripts
- `Platform/MacOS/Resources` — icon, logo and Mac preview images
- `Platform/MacOS/tests` — dylib probe test (`run_tests.sh`)

Preview images use fixed demo values.
