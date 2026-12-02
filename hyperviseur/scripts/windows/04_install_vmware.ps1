# Phase 4: install VMware Workstation Pro (free for personal use since 2024).
# Falls back to a direct Broadcom download if the winget package is gone.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 4 - install VMware Workstation Pro'

if (Is-Installed 'VMware Workstation*') {
    Log-Ok 'VMware Workstation already installed'
    exit 0
}

try {
    Winget-Install 'VMware.WorkstationPro'
} catch {
    Log-Warn "winget install failed: $($_.Exception.Message)"
    Log-Info 'falling back to direct installer download'
    # This URL is the stable short link Broadcom uses for the Pro Personal
    # installer. If it rots, the user has to grab it manually.
    $url = 'https://softwareupdate.vmware.com/cds/vmw-desktop/ws/latest/windows/core/VMware-workstation-full.exe'
    $exe = Join-Path $script:BuildDir 'vmware-setup.exe'
    Fetch-File $url $exe
    Start-Process -FilePath $exe -ArgumentList @('/s', '/v', '/qn EULAS_AGREED=1 SERIALNUMBER=') -Wait
}

# Expose vmrun on PATH (not always added by the installer).
$vmrun = (Get-ChildItem 'C:\Program Files*\VMware\VMware Workstation' -Filter vmrun.exe -ErrorAction SilentlyContinue |
          Select-Object -First 1).FullName
if ($vmrun) {
    Log-Ok "vmrun at $vmrun"
    $machinePath = [Environment]::GetEnvironmentVariable('Path', 'Machine')
    if ($machinePath -notlike "*VMware Workstation*") {
        [Environment]::SetEnvironmentVariable('Path',
            ($machinePath.TrimEnd(';') + ';' + (Split-Path $vmrun -Parent)),
            'Machine')
        Log-Ok 'added VMware Workstation to PATH (reopen your shell to pick it up)'
    }
} else {
    Log-Warn 'vmrun.exe not found; verify VMware installation'
}

Log-Ok 'Phase 4 done.'
