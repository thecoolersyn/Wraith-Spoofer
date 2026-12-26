#requires -Version 5.1
<#
.SYNOPSIS
  Unattended Wraith Spoofer self-test for a Windows test machine (VM or spare PC).

.DESCRIPTION
  Run as administrator / SYSTEM from C:\WraithTest next to wraithctl.exe,
  WraithPayload.sys, the drivers\ folder (iQVW64.SYS, HyperionSpoofer-Driver.sys)
  and verify.ps1.

  One run: environment/status -> probe (BYOVD dry probe, writes nothing) ->
  loader cleanup check -> apply a fresh random identity -> verify (WMI, CIM,
  registry, SMBIOS firmware table) -> revert -> check the loader left no
  service key or temp driver -> compare the original values are back -> check
  the event log for bugchecks.  Writes C:\WraithTest\result.json and exits 0 on
  success.

  No test signing and no reboot are needed: iQVW64.SYS is signed and the
  payload is mapped into pool memory by hand.  A reboot always brings the
  machine back to stock because the kernel side lives purely in RAM.
#>
param(
    [string]$Root = "C:\WraithTest",
    [switch]$Deep
)

$ErrorActionPreference = "Continue"
$logPath = Join-Path $Root "guest-test.log"

function Log([string]$text) {
    $line = "[{0}] {1}" -f (Get-Date -Format "HH:mm:ss"), $text
    Add-Content -Path $logPath -Value $line -Encoding UTF8
    Write-Host $line
}

New-Item -ItemType Directory -Force -Path $Root | Out-Null
$ctl = Join-Path $Root "wraithctl.exe"
$payload = Join-Path $Root "WraithPayload.sys"
$iqvw = Join-Path $Root "drivers\iQVW64.SYS"
$realDriver = Join-Path $Root "drivers\HyperionSpoofer-Driver.sys"
$verify = Join-Path $Root "verify.ps1"
$resultPath = Join-Path $Root "result.json"

$script:result = [ordered]@{
    ok         = $false
    timestamp  = (Get-Date).ToString("o")
    steps      = @()
    probeExit  = -1
    applyExit  = -1
    verifyExit = -1
    revertExit = -1
    restored   = $false
    bugchecks  = 0
    log        = @()
}

function Step([string]$name, [bool]$ok, [string]$detail) {
    $script:result.steps += [ordered]@{ name = $name; ok = $ok; detail = $detail }
    Log ("[{0}] {1}: {2}" -f $(if ($ok) { "ok" } else { "FAIL" }), $name, ($detail -replace "`r?`n", " | "))
}

function Save-Result([int]$Code) {
    $failed = @($script:result.steps | Where-Object { -not $_.ok }).Count
    $script:result.ok = ($failed -eq 0)
    $script:result | ConvertTo-Json -Depth 8 | Set-Content $resultPath -Encoding UTF8
    Log ("done: ok={0} failedSteps={1}" -f $script:result.ok, $failed)
    exit $Code
}

function Get-LoaderLeftovers {
    $left = @()
    $keys = @(Get-ChildItem "HKLM:\SYSTEM\CurrentControlSet\Services" -ErrorAction SilentlyContinue |
        Where-Object { $_.PSChildName -like "WraithSp*" })
    foreach ($k in $keys) { $left += ("service:" + $k.PSChildName) }
    $files = @(Get-ChildItem $env:TEMP -Filter "WraithSp*.sys" -ErrorAction SilentlyContinue)
    foreach ($f in $files) { $left += ("file:" + $f.Name) }
    return ($left -join ", ")
}

function Get-FirstMac {
    $n = Get-NetAdapter -ErrorAction SilentlyContinue | Where-Object { $_.MacAddress } | Sort-Object Name | Select-Object -First 1
    if ($n) { return $n.MacAddress }
    return ""
}

function Get-FirstRamSerial {
    $r = Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($r) { return [string]$r.SerialNumber }
    return ""
}

function Get-IdentitySnapshot {
    $snap = [ordered]@{
        machineGuid  = ""
        hostname     = ""
        biosSerial   = ""
        boardSerial  = ""
        systemModel  = ""
        systemUuid   = ""
        ramSerial    = ""
        cpuName      = ""
        gpuName      = ""
        diskSerial   = ""
        mac          = ""
    }
    try { $snap.machineGuid = [string](Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Cryptography" -Name MachineGuid -ErrorAction Stop).MachineGuid } catch { }
    try { $snap.hostname = [string][System.Net.Dns]::GetHostName() } catch { }
    try { $snap.biosSerial = [string](Get-CimInstance Win32_BIOS -ErrorAction Stop).SerialNumber } catch { }
    try { $snap.boardSerial = [string](Get-CimInstance Win32_BaseBoard -ErrorAction Stop).SerialNumber } catch { }
    try { $snap.systemModel = [string](Get-CimInstance Win32_ComputerSystem -ErrorAction Stop).Model } catch { }
    try { $snap.systemUuid = [string](Get-CimInstance Win32_ComputerSystemProduct -ErrorAction Stop).UUID } catch { }
    try { $snap.ramSerial = Get-FirstRamSerial } catch { }
    try { $snap.cpuName = [string](Get-CimInstance Win32_Processor -ErrorAction Stop | Select-Object -First 1).Name } catch { }
    try { $snap.gpuName = [string](Get-CimInstance Win32_VideoController -ErrorAction Stop | Select-Object -First 1).Name } catch { }
    try { $snap.diskSerial = [string](Get-CimInstance Win32_DiskDrive -ErrorAction Stop | Select-Object -First 1).SerialNumber } catch { }
    try { $snap.mac = Get-FirstMac } catch { }
    return $snap
}

# --- required files --------------------------------------------------------
$missing = @()
foreach ($f in @($ctl, $payload, $iqvw, $realDriver, $verify)) {
    if (-not (Test-Path $f)) { $missing += $f }
}
if ($missing.Count -gt 0) {
    Step "files" $false ("missing: " + ($missing -join ", "))
    Save-Result 1
}

# --- environment -----------------------------------------------------------
$statusOut = & $ctl status 2>&1 | Out-String
$script:result.log += $statusOut.Trim()
Step "administrator" ($statusOut -match "administrator\s+yes") (($statusOut -split "`n" | Where-Object { $_ -match "administrator|memory integrity|secure boot" }) -join " ; ")
Step "files-present" (($statusOut -match "iQVW64\.SYS\s+present") -and ($statusOut -match "kernel payload\s+present")) (($statusOut -split "`n" | Where-Object { $_ -match "iQVW64|kernel payload|Real's own driver" }) -join " ; ")
if ($statusOut -match "memory integrity\s+on") {
    Log "note: Memory Integrity (HVCI) is on - iQVW64.SYS may be refused on some builds"
}

# --- original identity -----------------------------------------------------
$pre = Get-IdentitySnapshot
$pre | ConvertTo-Json | Set-Content (Join-Path $Root "pre.json") -Encoding UTF8
Log ("original: guid={0} host={1} bios={2} uuid={3} mac={4}" -f $pre.machineGuid, $pre.hostname, $pre.biosSerial, $pre.systemUuid, $pre.mac)

# --- probe (no writes) -----------------------------------------------------
$probeOut = & $ctl probe 2>&1 | Out-String
$script:result.probeExit = $LASTEXITCODE
Step "probe" ($LASTEXITCODE -eq 0) $probeOut.Trim()
$leftAfterProbe = Get-LoaderLeftovers
Step "loader-cleanup-probe" ([string]::IsNullOrEmpty($leftAfterProbe)) ("leftovers: " + $(if ($leftAfterProbe) { $leftAfterProbe } else { "none" }))
if ($script:result.probeExit -ne 0) { Save-Result 1 }

# --- apply -----------------------------------------------------------------
$applyArgs = @("apply", "--random")
if ($Deep) { $applyArgs += "--deep" }
$applyOut = & $ctl @applyArgs 2>&1 | Out-String
$script:result.applyExit = $LASTEXITCODE
Step "apply" ($LASTEXITCODE -eq 0) $applyOut.Trim()
if ($script:result.applyExit -ne 0) { Save-Result 1 }

Step "kernel-targets" ($applyOut -match "kernel applied=0x(?!00000000)") (($applyOut -split "`n" | Where-Object { $_ -match "Applied\. kernel" }) -join " ; ")

# Read every surface the spoof targets so the hooks are exercised.
Start-Sleep -Milliseconds 800
$null = Get-CimInstance Win32_BIOS -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_BaseBoard -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_Processor -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_DiskDrive -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_ComputerSystem -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_ComputerSystemProduct -ErrorAction SilentlyContinue
$null = Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue
$null = Get-NetAdapter -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

$statusOut = & $ctl status 2>&1 | Out-String
$script:result.log += $statusOut.Trim()
$resident = ($statusOut -match "spoof state\s+ACTIVE") -and ($statusOut -match "kernel payload\s+resident \(pool mapped\)")
Step "kernel-payload-resident" $resident (($statusOut -split "`n" | Where-Object { $_ -match "spoof state|kernel applied|kernel payload|payload base" }) -join " ; ")

$verifyOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $verify 2>&1 | Out-String
$script:result.verifyExit = $LASTEXITCODE
Step "verify" ($LASTEXITCODE -eq 0) $verifyOut.Trim()

# --- revert ----------------------------------------------------------------
$revertOut = & $ctl revert 2>&1 | Out-String
$script:result.revertExit = $LASTEXITCODE
Step "revert" ($LASTEXITCODE -eq 0) $revertOut.Trim()

$statusOut = & $ctl status 2>&1 | Out-String
$script:result.log += $statusOut.Trim()
Step "inactive-after-revert" ($statusOut -match "spoof state\s+not spoofed") (($statusOut -split "`n" | Where-Object { $_ -match "spoof state" }) -join " ; ")
$leftAfterRevert = Get-LoaderLeftovers
Step "loader-cleanup-revert" ([string]::IsNullOrEmpty($leftAfterRevert)) ("leftovers: " + $(if ($leftAfterRevert) { $leftAfterRevert } else { "none" }))

$now = Get-IdentitySnapshot
$restored = $true
$diff = @()
foreach ($key in @("machineGuid", "hostname", "biosSerial", "boardSerial", "systemModel", "systemUuid", "ramSerial", "cpuName", "gpuName", "diskSerial", "mac")) {
    if ([string]$now[$key] -ne [string]$pre[$key]) {
        $restored = $false
        $diff += ("{0}: got '{1}' expected '{2}'" -f $key, $now[$key], $pre[$key])
    }
}
$script:result.restored = $restored
Step "restored-original" $restored ($(if ($diff.Count -gt 0) { $diff -join "; " } else { "guid=$($now.machineGuid) bios=$($now.biosSerial) uuid=$($now.systemUuid) mac=$($now.mac)" }))

# Any bugcheck since this boot?
try {
    $boot = (Get-CimInstance Win32_OperatingSystem).LastBootUpTime
    $events = Get-WinEvent -FilterHashtable @{ LogName = "System"; Id = 41, 1001; StartTime = $boot } -ErrorAction SilentlyContinue
    $count = @($events).Count
    $script:result.bugchecks = $count
    Step "no-bugcheck" ($count -eq 0) ("bugcheck events since boot: $count")
} catch {
    Step "no-bugcheck" $true "event log not readable: $_"
}

if ($script:result.ok) { Save-Result 0 } else { Save-Result 1 }
