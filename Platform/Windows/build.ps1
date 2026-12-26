#requires -Version 5.1
<#
.SYNOPSIS
  Builds Wraith Spoofer for Windows: manual-map kernel payload
  (WraithPayload.sys), GUI app (WraithSpoofer.exe), CLI (wraithctl.exe) and
  runs the host logic tests.

.DESCRIPTION
  Requirements on the Windows build machine:
    * Visual Studio 2022 (or Build Tools) with the C++ workload
    * Windows SDK 10 (matching the WDK)
    * WDK 10 (Windows Driver Kit) for the kernel headers and import libraries

  Nothing is signed or installed as a service: WraithPayload.sys is mapped into
  kernel pool at runtime through the signed iQVW64.SYS vulnerable driver
  (BYOVD), so no test signing and no reboot are needed before running the app.

  Output: Platform\Windows\build\bin\
    WraithSpoofer.exe, wraithctl.exe, WraithPayload.sys
    drivers\iQVW64.SYS, drivers\HyperionSpoofer-Driver.sys

.PARAMETER SkipDriver
  Do not build WraithPayload.sys.

.PARAMETER SkipApp
  Do not build the GUI app / CLI.

.PARAMETER RunTests
  Also run the host logic tests and the kernel source audit.
#>
param(
    [switch]$SkipDriver,
    [switch]$SkipApp,
    [switch]$RunTests
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root "build"
$bin = Join-Path $build "bin"
$obj = Join-Path $build "obj"
foreach ($d in @($build, $bin, (Join-Path $obj "driver"), (Join-Path $obj "app"), (Join-Path $obj "core"), (Join-Path $obj "ctl"), (Join-Path $obj "tests"))) {
    New-Item -ItemType Directory -Force -Path $d | Out-Null
}

function Write-Step([string]$Text) { Write-Host "== $Text" -ForegroundColor Cyan }
function Fail([string]$Text) { Write-Host "ERROR: $Text" -ForegroundColor Red; exit 1 }

function Find-VsRoot {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $path = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($path) { return $path.Trim() }
    }
    $cl = Get-Command cl.exe -ErrorAction SilentlyContinue
    if ($cl) { return "PATH" }
    return $null
}

function Find-VcTools([string]$VsRoot) {
    if ($VsRoot -eq "PATH") {
        $cl = (Get-Command cl.exe).Source
        $clDir = Split-Path $cl -Parent
        $msvcRoot = Split-Path (Split-Path $clDir -Parent) -Parent
        return @{
            Cl        = $cl
            Link      = (Join-Path $clDir "link.exe")
            VcInclude = (Join-Path $msvcRoot "include")
            VcLib     = (Join-Path $msvcRoot "lib\x64")
        }
    }
    $msvc = Join-Path $VsRoot "VC\Tools\MSVC"
    if (-not (Test-Path $msvc)) { return $null }
    $ver = Get-ChildItem $msvc -Directory | Sort-Object Name -Descending | Select-Object -First 1
    $clDir = Join-Path $ver.FullName "bin\Hostx64\x64"
    if (-not (Test-Path (Join-Path $clDir "cl.exe"))) { return $null }
    return @{
        Cl        = (Join-Path $clDir "cl.exe")
        Link      = (Join-Path $clDir "link.exe")
        VcInclude = (Join-Path $ver.FullName "include")
        VcLib     = (Join-Path $ver.FullName "lib\x64")
    }
}

function Find-Wdk {
    $kits = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10"
    $include = Join-Path $kits "Include"
    if (-not (Test-Path $include)) { return $null }
    $versions = @(Get-ChildItem $include -Directory |
        Where-Object { Test-Path (Join-Path $_.FullName "km\ntddk.h") } |
        Where-Object { Test-Path (Join-Path $kits "Lib\$($_.Name)\km\x64\ntoskrnl.lib") } |
        Sort-Object Name -Descending)
    if ($versions.Count -eq 0) { return $null }
    $v = $versions[0].Name
    return @{
        Kits      = $kits
        Version   = $v
        Include   = $include
        KmInclude = Join-Path $include "$v\km"
        Shared    = Join-Path $include "$v\shared"
        Ucrt      = Join-Path $include "$v\ucrt"
        UmInclude = Join-Path $include "$v\um"
        Winrt     = Join-Path $include "$v\winrt"
        KmLib     = Join-Path $kits "Lib\$v\km\x64"
        Lib       = Join-Path $kits "Lib\$v"
        Bin       = Join-Path $kits "bin\$v\x64"
    }
}

$vsRoot = Find-VsRoot
$vc = $null
if ($vsRoot) { $vc = Find-VcTools $vsRoot }
if (-not $vc) { Fail "Visual Studio 2022 / Build Tools with the C++ workload was not found. Install 'Desktop development with C++'." }
$wdk = Find-Wdk

function Invoke-Native([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { Fail "$(Split-Path -Leaf $Exe) failed with exit code $LASTEXITCODE" }
}

if ($RunTests) {
    Write-Step "host logic tests"
    $env:INCLUDE = @($vc.VcInclude, $wdk.Ucrt) -join ";"
    $env:LIB = @($vc.VcLib, "$($wdk.Lib)\ucrt\x64") -join ";"
    $testObj = Join-Path $obj "tests"
    Invoke-Native $vc.Cl @("/nologo", "/c", "/O2", "/W3", "/I$root\shared", "/Fo$testObj\", (Join-Path $root "shared\wraith_logic.c"))
    Invoke-Native $vc.Cl @("/nologo", "/c", "/O2", "/W3", "/I$root\shared", "/Fo$testObj\", (Join-Path $root "Tests\host\test_logic.c"))
    Invoke-Native $vc.Link @("/nologo", "/OUT:$bin\test_logic.exe", "$testObj\wraith_logic.obj", "$testObj\test_logic.obj")
    & "$bin\test_logic.exe"
    if ($LASTEXITCODE -ne 0) { Fail "host logic tests failed" }
    if (Get-Command python -ErrorAction SilentlyContinue) {
        Write-Step "driver source audit"
        python (Join-Path $root "Tests\audit_driver.py")
        if ($LASTEXITCODE -ne 0) { Fail "driver source audit failed" }
    } else {
        Write-Host "python not found - skipping Tests\audit_driver.py" -ForegroundColor Yellow
    }
}

# --------------------------------------------------------------------------
# Kernel payload (manual-mapped, no signing / no service)
# --------------------------------------------------------------------------
if (-not $SkipDriver) {
    if (-not $wdk) { Fail "WDK 10 was not found (need Include\<ver>\km\ntddk.h and Lib\<ver>\km\x64\ntoskrnl.lib). Install the Windows Driver Kit matching the Windows SDK." }
    Write-Step "kernel payload (WDK $($wdk.Version))"
    $driverSources = @(
        (Join-Path $root "Driver\wraith_payload.c"),
        (Join-Path $root "Driver\wraith_hook.c"),
        (Join-Path $root "Driver\wraith_smbios.c"),
        (Join-Path $root "Driver\wraith_storage.c"),
        (Join-Path $root "Driver\wraith_nic.c"),
        (Join-Path $root "shared\wraith_logic.c")
    )
    $env:INCLUDE = @($vc.VcInclude, $wdk.KmInclude, (Join-Path $wdk.KmInclude "crt"), $wdk.Shared, $wdk.Ucrt) -join ";"
    $env:LIB = @("$($wdk.KmLib)", $vc.VcLib) -join ";"
    # /GS- /Zl /GF-: no stack cookie, no default library directives and no string
    # pooling, so every import resolves to an ntoskrnl export (the loader maps
    # the image by hand and can only fix ntoskrnl imports).
    $dflags = @("/nologo", "/c", "/kernel", "/GS-", "/GF-", "/Gm-", "/Gy-", "/Zl", "/W4", "/std:c11", "/O2",
        "/D_AMD64_", "/D_WIN64", "/DWIN32=100", "/D_WIN32_WINNT=0x0A00", "/DNTDDI_VERSION=0x0A000000",
        "/I$root\shared", "/I$root\Driver", "/Fo$obj\driver\")
    Get-ChildItem (Join-Path $obj "driver") -Filter *.obj -ErrorAction SilentlyContinue | Remove-Item -Force
    Invoke-Native $vc.Cl ($dflags + $driverSources)
    $objs = @(Get-ChildItem (Join-Path $obj "driver") -Filter *.obj | ForEach-Object { $_.FullName })
    # /FIXED:NO keeps a base relocation table (the payload is mapped at an
    # arbitrary pool address); /NODEFAULTLIB makes an accidental CRT dependency
    # fail the link instead of adding imports the manual mapper cannot resolve.
    # libcntpr.lib supplies memcpy/memset when the compiler does not inline them.
    $linkArgs = @("/nologo", "/DRIVER", "/SUBSYSTEM:NATIVE", "/ENTRY:DriverEntry", "/FIXED:NO", "/NODEFAULTLIB",
        "/OUT:$bin\WraithPayload.sys", "ntoskrnl.lib", "hal.lib", "libcntpr.lib") + $objs
    Invoke-Native $vc.Link $linkArgs
}

# Payload inputs the app loads at runtime: the vulnerable driver and the
# optional Real 3.4.4 fallback driver.
$driversSrc = Join-Path $root "Resources\drivers"
$driversDst = Join-Path $bin "drivers"
New-Item -ItemType Directory -Force -Path $driversDst | Out-Null
foreach ($drv in @("iQVW64.SYS", "HyperionSpoofer-Driver.sys")) {
    $src = Join-Path $driversSrc $drv
    if (-not (Test-Path $src)) { Fail "missing runtime driver: $src" }
    Copy-Item -Force $src (Join-Path $driversDst $drv)
}

# --------------------------------------------------------------------------
# GUI app + CLI
# --------------------------------------------------------------------------
if (-not $SkipApp) {
    if (-not $wdk) { Fail "Windows SDK headers were not found (needed to compile the app)." }
    Write-Step "app + ctl (MSVC)"
    $env:INCLUDE = @("$root\shared", "$root\Core", "$root\App", $wdk.UmInclude, $wdk.Winrt, $wdk.Shared, $wdk.Ucrt, $vc.VcInclude) -join ";"
    $env:LIB = @("$($wdk.Lib)\um\x64", "$($wdk.Lib)\ucrt\x64", $vc.VcLib) -join ";"

    $coreSources = @(Get-ChildItem (Join-Path $root "Core") -Filter *.cpp | ForEach-Object { $_.FullName })
    $flags = @("/nologo", "/c", "/std:c++17", "/EHsc", "/O2", "/W3", "/utf-8", "/DUNICODE", "/D_UNICODE",
        "/D_WIN32_WINNT=0x0A00", "/Fo" + (Join-Path $obj "core") + "\")
    Invoke-Native $vc.Cl ($flags + $coreSources)
    Invoke-Native $vc.Cl @("/nologo", "/c", "/std:c11", "/O2", "/W3", "/I$root\shared", "/Fo" + (Join-Path $obj "core") + "\",
        (Join-Path $root "shared\wraith_logic.c"))

    $appSources = @(Get-ChildItem (Join-Path $root "App") -Filter *.cpp | ForEach-Object { $_.FullName })
    $appFlags = @("/nologo", "/c", "/std:c++17", "/EHsc", "/O2", "/W3", "/utf-8", "/DUNICODE", "/D_UNICODE",
        "/D_WIN32_WINNT=0x0A00", "/Fo" + (Join-Path $obj "app") + "\")
    Invoke-Native $vc.Cl ($appFlags + $appSources)
    Invoke-Native $vc.Cl @("/nologo", "/c", "/std:c++17", "/EHsc", "/O2", "/W3", "/utf-8", "/DUNICODE", "/D_UNICODE",
        "/I$root\shared", "/I$root\Core", "/Fo" + (Join-Path $obj "ctl") + "\", (Join-Path $root "Ctl\main.cpp"))

    $rcExe = Join-Path $wdk.Bin "rc.exe"
    if (-not (Test-Path $rcExe)) { $rcExe = (Get-Command rc.exe -ErrorAction SilentlyContinue).Source }
    $appRes = $null
    if ($rcExe -and (Test-Path $rcExe)) {
        $resPath = Join-Path $obj "app\app.res"
        Push-Location (Join-Path $root "App")
        & $rcExe /nologo /fo $resPath "app.rc"
        Pop-Location
        if ($LASTEXITCODE -eq 0 -and (Test-Path $resPath)) { $appRes = $resPath }
    } else {
        Write-Host "rc.exe not found - building without icon/manifest (the exe will not auto-elevate)" -ForegroundColor Yellow
    }

    $libs = @("user32.lib", "gdi32.lib", "gdiplus.lib", "dwmapi.lib", "winhttp.lib", "bcrypt.lib",
        "advapi32.lib", "setupapi.lib", "shell32.lib", "ole32.lib", "oleaut32.lib", "wbemuuid.lib",
        "iphlpapi.lib", "ws2_32.lib")
    $coreObjs = @(Get-ChildItem (Join-Path $obj "core") -Filter *.obj | ForEach-Object { $_.FullName })
    $appObjs = @(Get-ChildItem (Join-Path $obj "app") -Filter *.obj | ForEach-Object { $_.FullName })
    $ctlObj = Join-Path $obj "ctl\main.obj"

    Invoke-Native $vc.Link (@("/nologo", "/SUBSYSTEM:CONSOLE", "/OUT:$bin\wraithctl.exe") + $coreObjs + @($ctlObj) + $libs)
    $linkApp = @("/nologo", "/SUBSYSTEM:WINDOWS", "/MANIFEST:NO", "/OUT:$bin\WraithSpoofer.exe") + $appObjs + $coreObjs + $libs
    if ($appRes) { $linkApp += $appRes }
    Invoke-Native $vc.Link $linkApp
}

Write-Step "output"
Get-ChildItem $bin | Where-Object { $_.Extension -in ".exe", ".sys" } | ForEach-Object {
    Write-Host ("  {0,-22} {1,10:N0} bytes" -f $_.Name, $_.Length)
}
Get-ChildItem $driversDst | ForEach-Object {
    Write-Host ("  drivers\{0,-24} {1,10:N0} bytes" -f $_.Name, $_.Length)
}
Write-Host "`nNext steps on a test machine (run from an elevated prompt):" -ForegroundColor Green
Write-Host "  .\build\bin\wraithctl.exe status         (check iQVW64 + payload are present)"
Write-Host "  .\build\bin\wraithctl.exe probe          (BYOVD dry probe: resolves SMBIOS via kernel reads, writes nothing)"
Write-Host "  .\build\bin\WraithSpoofer.exe            (the app)"
Write-Host "  Tests\scripts\sandbox.ps1 -VMName WraithSandbox   (test inside a VM checkpoint first)"
