# Phase 10: deploy the built driver + hvctl into the target VM, start the
# driver, run vmx-check, collect DbgView output. Uses vmrun + VMware tools
# (installed in the guest after Phase 7) for file copy and remote run.

[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)] [string]$VmName,
    [string]$GuestUser     = 'target',
    [string]$GuestPassword = 'target',
    [ValidateSet('Debug','Release')] [string]$Configuration = 'Debug'
)

. (Join-Path $PSScriptRoot '_common.ps1')

Log-Info "Phase 10 - deploy to '$VmName'"

$vmx = (Get-ChildItem C:\VMs -Recurse -Filter "$VmName.vmx" -ErrorAction SilentlyContinue |
        Select-Object -First 1).FullName
if (-not $vmx) { throw "VM .vmx for '$VmName' not found under C:\VMs" }

$vmrun = (Get-ChildItem 'C:\Program Files*\VMware\VMware Workstation' -Filter vmrun.exe -ErrorAction SilentlyContinue |
          Select-Object -First 1).FullName
if (-not $vmrun) { throw 'vmrun.exe not found. Run Phase 4.' }

$sys = Join-Path $script:BuildDir "x64\$Configuration\hyperviseur.sys"
$cli = Join-Path $script:BuildDir "x64\$Configuration\hvctl.exe"
$cer = Join-Path $script:SecretsDir 'hv-test.cer'
foreach ($p in @($sys, $cli, $cer)) {
    if (-not (Test-Path $p)) { throw "missing $p" }
}

function GuestRun([string]$cmd, [switch]$Interactive) {
    $args = @('-T','ws','-gu',$GuestUser,'-gp',$GuestPassword,
              'runProgramInGuest',$vmx,
              '-activeWindow','-interactive','cmd.exe','/C',$cmd)
    & $vmrun @args
    return $LASTEXITCODE
}

function GuestCopy([string]$src, [string]$dst) {
    & $vmrun -T ws -gu $GuestUser -gp $GuestPassword copyFileFromHostToGuest $vmx $src $dst
    if ($LASTEXITCODE -ne 0) { throw "copy failed: $src -> $dst" }
}

# Ensure VM is running.
$state = & $vmrun list
if ($state -notmatch [regex]::Escape($vmx)) {
    Log-Info 'starting VM'
    & $vmrun -T ws start $vmx nogui
    Start-Sleep -Seconds 20
}

# Restore clean snapshot (idempotent deploy).
Log-Info "revertToSnapshot clean"
& $vmrun -T ws revertToSnapshot $vmx 'clean' | Out-Null
& $vmrun -T ws start $vmx nogui | Out-Null
Start-Sleep -Seconds 25

Log-Info 'copy files into guest C:\hv\'
GuestRun 'mkdir C:\hv 2>NUL' | Out-Null
GuestCopy $sys 'C:\hv\hyperviseur.sys'
GuestCopy $cli 'C:\hv\hvctl.exe'
GuestCopy $cer 'C:\hv\hv-test.cer'

Log-Info 'install cert in guest Trusted Root + Trusted Publishers'
GuestRun 'certutil -addstore -f Root C:\hv\hv-test.cer'       | Out-Null
GuestRun 'certutil -addstore -f TrustedPublisher C:\hv\hv-test.cer' | Out-Null

Log-Info 'sc create + start'
GuestRun 'sc create hyperviseur type= kernel binPath= C:\hv\hyperviseur.sys' | Out-Null
$rc = GuestRun 'sc start hyperviseur'
if ($rc -ne 0) {
    Log-Error "sc start failed (exit $rc). Pulling guest DbgView log."
}

Log-Info 'run hvctl.exe vmx-check'
GuestRun 'C:\hv\hvctl.exe vmx-check > C:\hv\hvctl.out 2>&1' | Out-Null
$local = Join-Path $script:BuildDir 'hvctl.out'
& $vmrun -T ws -gu $GuestUser -gp $GuestPassword copyFileFromGuestToHost $vmx 'C:\hv\hvctl.out' $local
if (Test-Path $local) {
    Write-Host '--- hvctl output ---' -ForegroundColor Magenta
    Get-Content $local
    Write-Host '--------------------' -ForegroundColor Magenta
}

Log-Info 'sc stop + delete'
GuestRun 'sc stop hyperviseur'   | Out-Null
GuestRun 'sc delete hyperviseur' | Out-Null

if (Test-Path $local) {
    $out = Get-Content $local -Raw
    if ($out -match 'vmx_supported\s*:\s*1' -and $out -match 'ept_supported\s*:\s*1') {
        Log-Ok 'M1 OK'
        exit 0
    }
}
Log-Error 'M1 FAIL: see output above'
exit 1
