# One-shot bootstrap: runs phases 0 through 4 (preflight + install chain).
# Does NOT touch BCD and does NOT reboot; those are explicit later steps.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

$phases = @(
    '00_preflight.ps1',
    '01_disable_hyperv.ps1',
    '02_install_tools.ps1',
    '03_install_wdk.ps1',
    '04_install_vmware.ps1'
)

foreach ($p in $phases) {
    $path = Join-Path $PSScriptRoot $p
    Log-Info "=== running $p ==="
    & powershell -NoProfile -ExecutionPolicy Bypass -File $path
    if ($LASTEXITCODE -ne 0) {
        Log-Error "phase $p failed (exit $LASTEXITCODE); halting bootstrap"
        exit $LASTEXITCODE
    }
}

Log-Ok 'bootstrap complete (phases 0-4).'
Log-Warn 'REBOOT NOW. Then: 05_configure_bcd.ps1, reboot, 06_create_cert.ps1, 07_create_vm.ps1, 09_build.ps1, 10_deploy_and_run.ps1.'
