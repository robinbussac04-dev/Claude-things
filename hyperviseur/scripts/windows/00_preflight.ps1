# Phase 0: refuse to proceed if the host cannot host this project.

. (Join-Path $PSScriptRoot '_common.ps1')

$fail = $false
function Check($label, $cond, $detail = '') {
    if ($cond) {
        Log-Ok "$label"
    } else {
        Log-Error "$label  $detail"
        $script:fail = $true
    }
}

Log-Info 'Phase 0 - preflight'

try { Assert-Admin;  Log-Ok 'elevated' }  catch { Log-Error $_.Exception.Message; $fail = $true }
try { Assert-X64;    Log-Ok 'x64 OS' }    catch { Log-Error $_.Exception.Message; $fail = $true }

$os = Get-CimInstance Win32_OperatingSystem
Check "Windows build >= 19041 (is $($os.BuildNumber))" ([int]$os.BuildNumber -ge 19041)

# CPU: GenuineIntel + VMX. Rely on CPUID through a .NET process invocation of
# a one-liner that reads CPUID via x86 intrinsics is overkill; we trust
# Get-ComputerInfo / Win32_Processor.
$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
Check "CPU is GenuineIntel ($($cpu.Manufacturer))" ($cpu.Manufacturer -eq 'GenuineIntel')
$vt = $cpu.VirtualizationFirmwareEnabled
Check "VT-x enabled in firmware" ([bool]$vt) 'enable Intel VT-x in BIOS/UEFI'

# Hyper-V present? Nested VT-x will refuse to work until this is off.
$ci = Get-ComputerInfo -Property HyperVisorPresent,HyperVRequirementVirtualizationFirmwareEnabled
if ($ci.HyperVisorPresent) {
    Log-Warn "HyperVisorPresent = True  (run Phase 1 to disable Hyper-V/HVCI then reboot)"
}

# Disk space on C:
$c = Get-PSDrive -Name C
$freeGb = [int]($c.Free / 1GB)
Check "free space on C: >= 80 GB (have $freeGb GB)" ($freeGb -ge 80)

# winget present
try { winget --version | Out-Null; Log-Ok 'winget on PATH' }
catch { Log-Error 'winget not found on PATH'; $fail = $true }

# Internet
try {
    $r = Invoke-WebRequest -Uri 'https://github.com' -UseBasicParsing -Method Head -TimeoutSec 10
    Check "reachable: github.com (status $($r.StatusCode))" ($r.StatusCode -ge 200 -and $r.StatusCode -lt 400)
} catch {
    Log-Error "github.com unreachable: $($_.Exception.Message)"
    $fail = $true
}

if ($fail) {
    Log-Error 'PREFLIGHT FAIL'
    exit 1
}
Log-Ok 'PREFLIGHT OK'
