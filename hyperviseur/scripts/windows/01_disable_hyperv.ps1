# Phase 1: tear Hyper-V, HVCI and VBS down so nested VT-x works.
# A reboot is required after this script. The script DOES NOT reboot.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 1 - disable Hyper-V / HVCI / VBS'

$features = @(
    'Microsoft-Hyper-V',
    'Microsoft-Hyper-V-All',
    'Microsoft-Hyper-V-Hypervisor',
    'HypervisorPlatform',
    'VirtualMachinePlatform',
    'Containers-DisposableClientVM'
)
foreach ($f in $features) {
    $state = (Get-WindowsOptionalFeature -Online -FeatureName $f -ErrorAction SilentlyContinue).State
    if ($state -eq 'Enabled') {
        Log-Info "disable feature $f"
        Disable-WindowsOptionalFeature -Online -FeatureName $f -NoRestart -ErrorAction SilentlyContinue | Out-Null
    } else {
        Log-Ok "feature $f already $state"
    }
}

# Memory integrity (HVCI)
$hvciKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity'
if (Test-Path $hvciKey) {
    Set-ItemProperty -Path $hvciKey -Name 'Enabled' -Value 0 -Type DWord
    Log-Ok 'HVCI Enabled -> 0'
}
$dgKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard'
if (Test-Path $dgKey) {
    Set-ItemProperty -Path $dgKey -Name 'EnableVirtualizationBasedSecurity' -Value 0 -Type DWord -ErrorAction SilentlyContinue
    Log-Ok 'VBS EnableVirtualizationBasedSecurity -> 0'
}

# Boot: tell the loader not to launch the hypervisor.
Log-Info 'bcdedit /set hypervisorlaunchtype off'
bcdedit /set hypervisorlaunchtype off | Out-Null

# Credential Guard
$lsaKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\Lsa'
Set-ItemProperty -Path $lsaKey -Name 'LsaCfgFlags' -Value 0 -Type DWord -ErrorAction SilentlyContinue

Log-Warn 'REBOOT REQUIRED before any VM or VT-x operation.'
Log-Ok   'Phase 1 done.'
