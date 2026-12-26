#requires -Version 5.1
<#
.SYNOPSIS
  Runs the Wraith self-test inside a Hyper-V VM and rolls the VM back to a
  checkpoint afterwards, so the BYOVD loader and kernel payload are exercised
  on a throwaway copy of Windows before they touch the real PC.

.DESCRIPTION
  First run (no VM yet):
      .\sandbox.ps1 -VMName WraithSandbox -Iso D:\isos\Win11.iso -VhdxPath D:\vms\WraithSandbox\disk.vhdx
    creates a Generation 2 VM and boots the Windows installer. Install Windows
    in the VM window, create a local administrator with a password, then run the
    same command again (without -Iso) to test.

  Test run (VM exists):
      .\sandbox.ps1 -VMName WraithSandbox -Credential (Get-Credential WraithAdmin)
    1. takes a checkpoint "wraith-clean" the first time
    2. zips build\bin (wraithctl.exe, WraithPayload.sys, drivers\) and
       Tests\scripts, copies it into the VM over PowerShell Direct
    3. runs guest-test.ps1 as SYSTEM: probe -> apply -> verify -> revert ->
       verify restored -> loader cleanup -> bugcheck check  (no reboot needed)
    4. prints the guest result, restores the checkpoint and starts the VM again

  Nothing in the VM survives the run: Restore-VMSnapshot puts the VM back to the
  clean state, exactly like restoring a snapshot by hand.

  Note: the VM must not have Memory Integrity (HVCI) on and must not block
  iQVW64.SYS through the Microsoft vulnerable driver blocklist; a clean Windows
  install normally allows it and the guest test reports the loader error if not.
#>
param(
    [string]$VMName = "WraithSandbox",
    [string]$Iso = "",
    [string]$VhdxPath = "",
    [string]$BuildDir = "",
    [PSCredential]$Credential,
    [string]$CheckpointName = "wraith-clean",
    [int]$TimeoutMinutes = 20,
    [switch]$SkipRestore,
    [switch]$KeepRunning
)

$ErrorActionPreference = "Stop"

function Fail([string]$Text) { Write-Host "ERROR: $Text" -ForegroundColor Red; exit 1 }
function Step([string]$Text) { Write-Host "== $Text" -ForegroundColor Cyan }

if (-not (Get-Command Get-VM -ErrorAction SilentlyContinue)) {
    Fail "Hyper-V PowerShell module not found. Enable Hyper-V (Windows Pro/Enterprise) or use Tests\qemu-vm.sh on macOS, or run Tests\scripts\safe-apply.ps1 on this PC."
}
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path))
if (-not $BuildDir) { $BuildDir = Join-Path $root "build\bin" }

$vm = Get-VM -Name $VMName -ErrorAction SilentlyContinue
if (-not $vm) {
    if (-not $Iso -or -not $VhdxPath) {
        Fail "VM '$VMName' does not exist. Re-run with -Iso <windows.iso> -VhdxPath <disk.vhdx> to create it (Windows installs once, then run again)."
    }
    Step "creating VM $VMName"
    $dir = Split-Path -Parent $VhdxPath
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    New-VHD -Path $VhdxPath -SizeBytes 64GB -Dynamic | Out-Null
    New-VM -Name $VMName -Generation 2 -MemoryStartupBytes 4GB -VHDPath $VhdxPath -SwitchName "" | Out-Null
    # if there is no virtual switch yet, leave the VM unconnected (the test does not need a network)
    $dvd = Add-VMDvdDrive -VMName $VMName -Path $Iso
    Set-VMFirmware -VMName $VMName -EnableSecureBoot Off -BootOrder $dvd
    Set-VMMemory -VMName $VMName -DynamicMemoryEnabled $true -MinimumBytes 2GB -MaximumBytes 8GB
    Start-VM -Name $VMName
    Write-Host "VM created and started. Finish the Windows installation in the VM window, create a local admin" -ForegroundColor Green
    Write-Host "account, then run this script again with -Credential (Get-Credential <that admin>)." -ForegroundColor Green
    exit 0
}

if (-not $Credential) { Fail "Pass -Credential (a local administrator inside the VM) for PowerShell Direct." }
foreach ($need in @("wraithctl.exe", "WraithPayload.sys", "drivers\iQVW64.SYS", "drivers\HyperionSpoofer-Driver.sys")) {
    if (-not (Test-Path (Join-Path $BuildDir $need))) {
        Fail "build\bin\$need is missing. Run build.ps1 first."
    }
}

if ($vm.State -ne "Running") { Start-VM -Name $VMName | Out-Null }

Step "waiting for PowerShell Direct in the VM"
$ready = $false
for ($i = 0; $i -lt 90; $i++) {
    try {
        $null = Invoke-Command -VMName $VMName -Credential $Credential -ScriptBlock { $true } -ErrorAction Stop
        $ready = $true
        break
    } catch {
        Start-Sleep -Seconds 4
    }
}
if (-not $ready) { Fail "PowerShell Direct did not answer. Is the VM booted, integration services on, and the credential a local admin?" }

Step "taking checkpoint '$CheckpointName' (only if missing)"
$snapshot = Get-VMSnapshot -VMName $VMName -Name $CheckpointName -ErrorAction SilentlyContinue
if (-not $snapshot) {
    Checkpoint-VM -Name $VMName -SnapshotName $CheckpointName | Out-Null
    Write-Host "  checkpoint created"
} else {
    Write-Host "  using existing checkpoint"
}

Step "packing test files"
$stage = Join-Path $env:TEMP "wraith-sandbox-stage"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path (Join-Path $stage "drivers") | Out-Null
Copy-Item (Join-Path $BuildDir "wraithctl.exe") $stage
Copy-Item (Join-Path $BuildDir "WraithPayload.sys") $stage
Copy-Item (Join-Path $BuildDir "drivers\iQVW64.SYS") (Join-Path $stage "drivers")
Copy-Item (Join-Path $BuildDir "drivers\HyperionSpoofer-Driver.sys") (Join-Path $stage "drivers")
if (Test-Path (Join-Path $BuildDir "WraithSpoofer.exe")) { Copy-Item (Join-Path $BuildDir "WraithSpoofer.exe") $stage }
Copy-Item (Join-Path $root "Tests\scripts\guest-test.ps1") $stage
Copy-Item (Join-Path $root "Tests\scripts\verify.ps1") $stage
$zip = Join-Path $env:TEMP "wraith-sandbox.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -Force

Copy-VMFile -VMName $VMName -SourcePath $zip -DestinationPath "C:\WraithTest.zip" -CreateFullPath -FileSource Host -Force

Step "starting the guest test (probe -> apply -> verify -> revert, no reboot)"
Invoke-Command -VMName $VMName -Credential $Credential -ScriptBlock {
    if (Test-Path "C:\WraithTest") { Remove-Item "C:\WraithTest" -Recurse -Force -ErrorAction SilentlyContinue }
    New-Item -ItemType Directory -Force -Path "C:\WraithTest" | Out-Null
    Expand-Archive -Path "C:\WraithTest.zip" -DestinationPath "C:\WraithTest" -Force
    Unregister-ScheduledTask -TaskName "WraithGuestTest" -Confirm:$false -ErrorAction SilentlyContinue
    $action = New-ScheduledTaskAction -Execute "powershell.exe" -Argument '-NoProfile -ExecutionPolicy Bypass -File "C:\WraithTest\guest-test.ps1"'
    $trigger = New-ScheduledTaskTrigger -Once -At (Get-Date).AddSeconds(5)
    $principal = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
    Register-ScheduledTask -TaskName "WraithGuestTest" -Action $action -Trigger $trigger -Principal $principal -Force | Out-Null
    Start-ScheduledTask -TaskName "WraithGuestTest"
} -ErrorAction Stop

Step "waiting for the guest result (up to $TimeoutMinutes min)"
$resultJson = $null
$deadline = (Get-Date).AddMinutes($TimeoutMinutes)
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 8
    try {
        $text = Invoke-Command -VMName $VMName -Credential $Credential -ScriptBlock {
            if (Test-Path "C:\WraithTest\result.json") { Get-Content "C:\WraithTest\result.json" -Raw } else { $null }
        } -ErrorAction Stop
        if ($text -and $text.Trim().Length -gt 2) {
            $parsed = $text | ConvertFrom-Json
            if ($null -ne $parsed.ok -and $parsed.steps) {
                $resultJson = $parsed
                break
            }
        }
    } catch {
        # PowerShell Direct temporarily unavailable
    }
}

$exitCode = 1
if ($resultJson) {
    Write-Host ""
    Write-Host ("Guest result: ok={0} bugchecks={1}" -f $resultJson.ok, $resultJson.bugchecks) -ForegroundColor $(if ($resultJson.ok) { "Green" } else { "Yellow" })
    foreach ($s in $resultJson.steps) {
        $mark = if ($s.ok) { "ok  " } else { "FAIL" }
        Write-Host ("  {0} {1,-24} {2}" -f $mark, $s.name, $s.detail)
        if (-not $s.ok) {
            $excerpt = ($s.detail -split "`n" | Select-Object -First 12) -join "`n"
            Write-Host ($excerpt -replace "(?m)^", "        ") -ForegroundColor DarkGray
        }
    }
    if ($resultJson.ok) { $exitCode = 0 }
} else {
    Write-Host "No guest result within $TimeoutMinutes minutes." -ForegroundColor Red
    try {
        $log = Invoke-Command -VMName $VMName -Credential $Credential -ScriptBlock {
            if (Test-Path "C:\WraithTest\guest-test.log") { Get-Content "C:\WraithTest\guest-test.log" -Raw } else { $null }
        } -ErrorAction Stop
        if ($log) { Write-Host "guest-test.log:" -ForegroundColor DarkGray; Write-Host $log -ForegroundColor DarkGray }
    } catch { }
}

if (-not $SkipRestore) {
    Step "restoring checkpoint '$CheckpointName'"
    if ($vm.State -eq "Running") { Stop-VM -Name $VMName -TurnOff -Force | Out-Null }
    Restore-VMSnapshot -VMName $VMName -Name $CheckpointName -Confirm:$false | Out-Null
    if (-not $KeepRunning) { Start-VM -Name $VMName | Out-Null }
    Write-Host "  VM rolled back to '$CheckpointName'"
}

exit $exitCode
