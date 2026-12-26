#requires -Version 5.1
<#
.SYNOPSIS
  Guarded live test of Wraith Spoofer on this PC (bare metal), built so that a
  crash cannot leave the machine modified.

.DESCRIPTION
  What makes it safe:
    1. requires administrator, wraithctl.exe, WraithPayload.sys and the
       drivers\ folder (iQVW64.SYS signed vulnerable driver + optional Real
       fallback driver); no test signing and no reboot are needed
    2. creates a System Restore point and exports the BCD store
    3. registers a startup watchdog task that runs "wraithctl revert" at the
       next boot - if the machine ever bugchecked, the next boot restores the
       registry / EDID values automatically (after a restart the kernel is
       stock again, so the watchdog never touches the old pool address)
    4. runs "wraithctl probe" (loads iQVW64, resolves and validates the SMBIOS
       path through kernel reads, writes nothing) and stops here if it fails
    5. applies a fresh random identity, reads the spoofed surfaces back through
       WMI/CIM/registry/firmware table and runs verify.ps1
    6. removes the watchdog only after all checks passed

  The kernel payload lives purely in pool memory mapped by the loader, so a
  restart always returns the machine to stock even if every script step is lost.

.PARAMETER UseDraft
  Apply the draft identity from state.json instead of a fresh random identity.

.PARAMETER SkipRestorePoint
  Skip Checkpoint-Computer (it is slow and needs System Protection enabled).

.PARAMETER RevertAtEnd
  Revert right after verification and check that the original values came back.

.PARAMETER Deep
  Also apply the deep disk mode (storport physical serial patch).

.PARAMETER KeepWatchdog
  Leave the startup watchdog task registered after success.
#>
param(
    [switch]$UseDraft,
    [switch]$SkipRestorePoint,
    [switch]$RevertAtEnd,
    [switch]$Deep,
    [switch]$KeepWatchdog
)

$ErrorActionPreference = "Stop"
$script:exitCode = 1

function Step([string]$Text) { Write-Host "`n== $Text" -ForegroundColor Cyan }
function Info([string]$Text) { Write-Host "   $Text" }
function Warn([string]$Text) { Write-Host "   ! $Text" -ForegroundColor Yellow }
function Fail([string]$Text) { Write-Host "   FAILED: $Text" -ForegroundColor Red; exit 1 }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { Fail "Run this script as administrator (it loads the vulnerable driver and changes the registry)." }

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))
$ctl = Join-Path $root "build\bin\wraithctl.exe"
if (-not (Test-Path $ctl)) { $ctl = Join-Path $root "build\windows\wraithctl.exe" }
$verify = Join-Path $PSScriptRoot "verify.ps1"
if (-not (Test-Path $ctl)) { Fail "wraithctl.exe not found. Run build.ps1 first." }
$bin = Split-Path $ctl -Parent
$payload = Join-Path $bin "WraithPayload.sys"
if (-not (Test-Path $payload)) { Fail "WraithPayload.sys must sit next to wraithctl.exe ($payload). The zig cross-build does not produce the payload - run build.ps1 on Windows." }
foreach ($drv in @("iQVW64.SYS", "HyperionSpoofer-Driver.sys")) {
    if (-not (Test-Path (Join-Path $bin "drivers\$drv"))) { Fail "drivers\$drv must sit next to wraithctl.exe ($(Join-Path $bin "drivers\$drv")). Run build.ps1 on Windows." }
}

$logDir = Join-Path $root "logs"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$logFile = Join-Path $logDir ("safe-apply-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))
Start-Transcript -Path $logFile -Force | Out-Null

$watchdog = "WraithSpooferWatchdog"
$watchdogRegistered = $false
$success = $false

try {
    Step "1/6 driver environment"
    $status = & $ctl status 2>&1 | Out-String
    Write-Host $status
    if ($status -match "memory integrity\s+on") {
        Warn "Memory Integrity (HVCI) is on. It can refuse iQVW64.SYS (or the Microsoft vulnerable driver blocklist can): turn it off in Windows Security > Device security > Core isolation if probe fails."
    }
    if ($status -notmatch "iQVW64\.SYS\s+present") { Fail "iQVW64.SYS is missing next to wraithctl.exe." }
    if ($status -notmatch "kernel payload\s+present") { Fail "WraithPayload.sys is missing next to wraithctl.exe." }

    Step "2/6 restore point and BCD backup"
    if (-not $SkipRestorePoint) {
        try {
            Checkpoint-Computer -Description "Wraith Spoofer pre-test" -RestorePointType MODIFY_SETTINGS -ErrorAction Stop
            Info "System Restore point created"
        } catch {
            Warn ("System Restore point failed: " + $_.Exception.Message)
        }
    } else {
        Info "restore point skipped"
    }
    $bcd = Join-Path $env:ProgramData "Wraith Spoofer\Backups\bcd-export"
    New-Item -ItemType Directory -Force -Path (Split-Path $bcd -Parent) | Out-Null
    & bcdedit.exe /export $bcd | Out-Null
    if ($LASTEXITCODE -eq 0) { Info "BCD exported to $bcd" } else { Warn "bcdedit /export failed (continuing)" }

    Step "3/6 watchdog task"
    $action = New-ScheduledTaskAction -Execute $ctl -Argument "revert"
    $trigger = New-ScheduledTaskTrigger -AtStartup
    $principal = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
    Register-ScheduledTask -TaskName $watchdog -Action $action -Trigger $trigger -Principal $principal -Force | Out-Null
    $watchdogRegistered = $true
    Info "at the next start '$watchdog' runs: wraithctl revert"

    Step "4/6 probe (no writes)"
    & $ctl probe 2>&1 | Out-String | Write-Host
    if ($LASTEXITCODE -ne 0) {
        if ($watchdogRegistered) {
            Unregister-ScheduledTask -TaskName $watchdog -Confirm:$false -ErrorAction SilentlyContinue
            $watchdogRegistered = $false
        }
        Fail "probe failed - nothing was written. See the probe report above (HVCI / vulnerable driver blocklist are the usual causes)."
    }

    Step "5/6 apply + verify"
    $applyArgs = @("apply")
    if (-not $UseDraft) { $applyArgs += "--random" }
    if ($Deep) { $applyArgs += "--deep" }
    & $ctl @applyArgs 2>&1 | Out-String | Write-Host
    if ($LASTEXITCODE -ne 0) { Fail "apply failed; state may be half-applied. Keep the watchdog or run: $ctl revert" }
    Start-Sleep -Milliseconds 800

    Write-Host ""
    Info "reading the spoofed surfaces back (WMI/CIM, registry, SMBIOS table) ..."
    $null = Get-CimInstance Win32_BIOS -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_BaseBoard -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_Processor -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_DiskDrive -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_ComputerSystemProduct -ErrorAction SilentlyContinue
    $null = Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue
    $null = Get-NetAdapter -ErrorAction SilentlyContinue
    & $ctl status 2>&1 | Out-String | Write-Host

    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $verify 2>&1 | Out-String | Write-Host
    $verifyExit = $LASTEXITCODE
    if ($verifyExit -ne 0) {
        Warn "verify.ps1 reported $verifyExit. The spoof is still active; run '$ctl revert' to go back, or restart."
    }

    Step "6/6 result"
    if ($RevertAtEnd) {
        & $ctl revert 2>&1 | Out-String | Write-Host
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $verify 2>&1 | Out-String | Write-Host
        Info "reverted (verify exit $LASTEXITCODE, 3 means no spoof is active)"
    }

    if ($verifyExit -eq 0) {
        $success = $true
        if (-not $KeepWatchdog -and $watchdogRegistered) {
            Unregister-ScheduledTask -TaskName $watchdog -Confirm:$false -ErrorAction SilentlyContinue
            $watchdogRegistered = $false
            Info "watchdog removed (every check passed)"
        }
        Write-Host "`nSAFE-APPLY PASSED" -ForegroundColor Green
        Write-Host "  The spoof is active. Open WraithSpoofer.exe to use the UI, or run '$ctl revert' to restore." -ForegroundColor Green
        Write-Host "  A restart ends the spoof (the payload only lives in pool memory)." -ForegroundColor Green
        $script:exitCode = 0
    } else {
        Write-Host "`nSAFE-APPLY finished with mismatches - check the DIFF lines above." -ForegroundColor Yellow
        $script:exitCode = 2
    }
} catch {
    Write-Host "`nERROR: $_" -ForegroundColor Red
    $script:exitCode = 1
} finally {
    if ($watchdogRegistered) {
        $task = Get-ScheduledTask -TaskName $watchdog -ErrorAction SilentlyContinue
        if ($task) { Info "watchdog '$watchdog' stays registered and will revert at the next start" }
    }
    try { Stop-Transcript | Out-Null } catch { }
    Write-Host "log: $logFile"
}
exit $script:exitCode
