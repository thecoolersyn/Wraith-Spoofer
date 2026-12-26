#requires -Version 5.1
<#
.SYNOPSIS
  Read-only verification of a Wraith spoof: compares what Windows actually
  reports (CIM/WMI, registry and the SMBIOS firmware table) against the
  identity in state.json.

  Writes nothing. Exit code 0 = everything matched, 2 = mismatches, 3 = no
  active spoof in state.json.

.PARAMETER StatePath
  Path to state.json (default %ProgramData%\Wraith Spoofer\state.json).

.PARAMETER ShowAll
  Print every value even when it matches.
#>
param(
    [string]$StatePath = "$env:ProgramData\Wraith Spoofer\state.json",
    [switch]$ShowAll
)

$ErrorActionPreference = "Stop"

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public class SmbiosInfo
{
    public string Manufacturer = "";
    public string Product = "";
    public string Serial = "";
    public string BoardSerial = "";
    public string BiosVersion = "";
    public string BiosDate = "";
    public string CpuVersion = "";
    public string CpuId = "";
    public string RamSerial = "";
    public string SystemUuid = "";
}

public static class WraithVerify
{
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint GetSystemFirmwareTable(uint provider, uint id, byte[] buffer, uint size);
    [DllImport("kernel32.dll")]
    static extern ulong GetTickCount64();
    [DllImport("kernel32.dll")]
    static extern void GetSystemTimeAsFileTime(out long fileTime);

    public static string Boot()
    {
        long ft;
        GetSystemTimeAsFileTime(out ft);
        ulong nowSeconds = (ulong)ft / 10000000UL;
        if (nowSeconds < 11644473600UL) return "0";
        nowSeconds -= 11644473600UL;
        ulong up = GetTickCount64() / 1000UL;
        return (nowSeconds > up ? nowSeconds - up : 0).ToString();
    }

    static string Str(byte[] b, int p, int slen, int fieldOff)
    {
        if (fieldOff >= slen) return "";
        int idx = b[p + fieldOff];
        if (idx == 0) return "";
        int q = p + slen;
        int cur = 1;
        while (cur < idx)
        {
            while (q < b.Length && b[q] != 0) q++;
            if (q >= b.Length) return "";
            q++;
            cur++;
        }
        int start = q;
        while (q < b.Length && b[q] != 0) q++;
        if (q <= start) return "";
        return Encoding.ASCII.GetString(b, start, q - start).Trim();
    }

    static string Hex(byte[] b, int p, int slen, int off, int n)
    {
        if (off + n > slen) return "";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < n; i++) sb.Append(b[p + off + i].ToString("X2"));
        return sb.ToString();
    }

    static SmbiosInfo Parse(byte[] b, int off, int len)
    {
        if (b == null || off + 4 >= b.Length || len < 0x30) return null;
        int end = Math.Min(off + len, b.Length);
        SmbiosInfo info = new SmbiosInfo();
        int p = off;
        int guard = 0;
        while (p + 4 <= end && guard++ < 4096)
        {
            int type = b[p];
            int slen = b[p + 1];
            if (slen < 4 || p + slen > end) break;
            if (type == 0)
            {
                info.BiosVersion = Str(b, p, slen, 0x05);
                info.BiosDate = Str(b, p, slen, 0x08);
            }
            else if (type == 1)
            {
                info.Manufacturer = Str(b, p, slen, 0x04);
                info.Product = Str(b, p, slen, 0x05);
                info.Serial = Str(b, p, slen, 0x07);
                if (slen >= 0x18)
                {
                    byte[] g = new byte[16];
                    Array.Copy(b, p + 0x08, g, 0, 16);
                    Array.Reverse(g, 0, 4);
                    Array.Reverse(g, 4, 2);
                    Array.Reverse(g, 6, 2);
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < 16; i++)
                    {
                        if (i == 4 || i == 6 || i == 8 || i == 10) sb.Append('-');
                        sb.Append(g[i].ToString("X2"));
                    }
                    info.SystemUuid = sb.ToString();
                }
            }
            else if (type == 2)
            {
                info.BoardSerial = Str(b, p, slen, 0x07);
            }
            else if (type == 4)
            {
                info.CpuVersion = Str(b, p, slen, 0x10);
                info.CpuId = Hex(b, p, slen, 0x08, 8);
            }
            else if (type == 17)
            {
                info.RamSerial = Str(b, p, slen, 0x18);
            }
            int q = p + slen;
            while (q + 1 < end && !(b[q] == 0 && b[q + 1] == 0)) q++;
            p = q + 2;
            if (type == 127) break;
        }
        return info;
    }

    public static SmbiosInfo SmbiosFromFirmware()
    {
        try
        {
            uint size = GetSystemFirmwareTable(0x52534D42, 0, null, 0);
            if (size < 8 + 0x30 || size > 1024 * 1024) return null;
            byte[] buf = new byte[size];
            uint got = GetSystemFirmwareTable(0x52534D42, 0, buf, size);
            if (got < 8 + 0x30) return null;
            int tableLen = BitConverter.ToInt32(buf, 4);
            if (tableLen < 0x30 || 8 + tableLen > got) return null;
            return Parse(buf, 8, tableLen);
        }
        catch { return null; }
    }

}
'@

$script:mismatch = 0

function Check([string]$Name, [bool]$Ok, [string]$Actual, [string]$Expected) {
    if ($Ok) {
        if ($ShowAll) { Write-Host ("  ok    {0,-30} {1}" -f $Name, $Actual) -ForegroundColor DarkGray }
    } else {
        $script:mismatch++
        Write-Host ("  DIFF  {0,-30} {1}   (expected {2})" -f $Name, $Actual, $Expected) -ForegroundColor Yellow
    }
}

function SlotMatch([string]$Reported, [string]$Wanted) {
    if ($null -eq $Reported) { return $false }
    $r = $Reported.Trim()
    if ($r.Length -eq 0) { return $false }
    if ($r -ieq $Wanted) { return $true }
    if ($Wanted.Length -ge $r.Length -and $Wanted.Substring(0, $r.Length) -ieq $r) { return $true }
    return $false
}

if (-not (Test-Path $StatePath)) {
    Write-Host "No state.json at $StatePath - nothing to verify." -ForegroundColor Yellow
    exit 3
}
$state = Get-Content $StatePath -Raw | ConvertFrom-Json
if (-not $state.active) {
    Write-Host "No spoof is active in state.json." -ForegroundColor Yellow
    exit 3
}
$id = $state.activeSpoof.identity
if (-not $id) { $id = $state.draftIdentity }

Write-Host "Wraith verification against the active identity" -ForegroundColor Cyan
Write-Host "  boot id saved=$($state.bootId) now=$([WraithVerify]::Boot())"

$machineGuid = (Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Cryptography" -Name MachineGuid).MachineGuid
$cs = Get-CimInstance Win32_ComputerSystem
$bios = Get-CimInstance Win32_BIOS
$board = Get-CimInstance Win32_BaseBoard
$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
$gpu = Get-CimInstance Win32_VideoController | Select-Object -First 1
$disks = Get-CimInstance Win32_DiskDrive
$os = Get-CimInstance Win32_OperatingSystem
$nics = Get-NetAdapter -ErrorAction SilentlyContinue

Check "Machine GUID" ($machineGuid -ieq $id.machineGuid) $machineGuid $id.machineGuid
Check "Hostname" ($os.CSName -ieq $id.hostname) $os.CSName $id.hostname
Check "System Manufacturer" (SlotMatch $cs.Manufacturer $id.systemManufacturer) $cs.Manufacturer $id.systemManufacturer
Check "System Model" (SlotMatch $cs.Model $id.systemModel) $cs.Model $id.systemModel
Check "Serial Number (WMI)" (SlotMatch $bios.SerialNumber $id.serialNumber) $bios.SerialNumber $id.serialNumber
Check "Board Serial (WMI)" (SlotMatch $board.SerialNumber $id.boardSerial) $board.SerialNumber $id.boardSerial
Check "BIOS Version (WMI)" (SlotMatch $bios.SMBIOSBIOSVersion $id.biosVersion) $bios.SMBIOSBIOSVersion $id.biosVersion
Check "CPU Model" ((SlotMatch $cpu.Name $id.hardware.cpu.model) -or (SlotMatch $cpu.Name "$($id.hardware.cpu.company) $($id.hardware.cpu.model)")) $cpu.Name $id.hardware.cpu.model
Check "CPU Serial (ProcessorId)" ($cpu.ProcessorId -ieq $id.hardware.cpu.serial) $cpu.ProcessorId $id.hardware.cpu.serial
Check "GPU Model" ((SlotMatch $gpu.Name $id.hardware.gpu.model) -or (SlotMatch $gpu.Name "$($id.hardware.gpu.company) $($id.hardware.gpu.model)")) $gpu.Name $id.hardware.gpu.model

$ssdOk = $false
$diskText = ""
foreach ($d in $disks) {
    $diskText = "$($d.SerialNumber) / $($d.Model)"
    if (SlotMatch $d.SerialNumber $id.hardware.ssd.serial) { $ssdOk = $true }
}
Check "SSD Serial (WMI)" $ssdOk $diskText $id.hardware.ssd.serial

$macOk = $false
$macText = ""
foreach ($n in $nics) {
    $macText = $n.MacAddress
    if ($n.MacAddress -ieq $id.macAddress) { $macOk = $true }
}
Check "MAC Address (net adapter)" $macOk $macText $id.macAddress

$fw = [WraithVerify]::SmbiosFromFirmware()
if ($fw) {
    Check "Serial (firmware table)" (SlotMatch $fw.Serial $id.serialNumber) $fw.Serial $id.serialNumber
    Check "Model (firmware table)" (SlotMatch $fw.Product $id.systemModel) $fw.Product $id.systemModel
    Check "Board Serial (firmware table)" (SlotMatch $fw.BoardSerial $id.boardSerial) $fw.BoardSerial $id.boardSerial
    Check "RAM Serial (firmware table)" (SlotMatch $fw.RamSerial $id.hardware.ram.serial) $fw.RamSerial $id.hardware.ram.serial
    Check "BIOS Version (firmware table)" (SlotMatch $fw.BiosVersion $id.biosVersion) $fw.BiosVersion $id.biosVersion
} else {
    Write-Host "  note  firmware SMBIOS table not readable on this system" -ForegroundColor DarkGray
}
$ctl = Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "build\bin\wraithctl.exe"
if (-not (Test-Path $ctl)) { $ctl = Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "build\windows\wraithctl.exe" }
if (Test-Path $ctl) {
    & $ctl verify --json | Out-Null
    if ($LASTEXITCODE -eq 0) {
        Write-Host "  ok    wraithctl verify             matched" -ForegroundColor DarkGray
    } elseif ($LASTEXITCODE -eq 2) {
        $script:mismatch++
        Write-Host "  DIFF  wraithctl verify             reported mismatches" -ForegroundColor Yellow
    }
}

if ($script:mismatch -eq 0) {
    Write-Host "`nVERIFIED - every checked identifier matches the active identity." -ForegroundColor Green
    exit 0
}
Write-Host "`n$script:mismatch mismatch(es)." -ForegroundColor Yellow
exit 2
