# Phase 8 (optional): install WSL Ubuntu 24.04 and build Bochs with
# --enable-vmx=2 inside it.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 8 - WSL + Bochs'

# Install WSL + Ubuntu 24.04 if needed.
$distros = (wsl --list --quiet) 2>$null
if (-not ($distros -match 'Ubuntu-24.04')) {
    Log-Info 'installing WSL Ubuntu-24.04'
    wsl --install -d Ubuntu-24.04 --no-launch
    Log-Warn 'If this is a fresh WSL install, a reboot may be needed before Ubuntu can start.'
    Log-Warn 'Re-run this script after reboot.'
    exit 0
}

# Copy the build script into WSL and run it.
$shScript = Join-Path $script:RepoRoot 'scripts\wsl\build_bochs.sh'
if (-not (Test-Path $shScript)) { throw "missing $shScript" }

Log-Info 'running build_bochs.sh under WSL (may take 5-10 min)'
$wslPath = (wsl wslpath -a "$shScript" ).Trim()
wsl -d Ubuntu-24.04 -- bash -lc "chmod +x '$wslPath' && '$wslPath'"
if ($LASTEXITCODE -ne 0) { throw "Bochs build failed under WSL (exit $LASTEXITCODE)" }

Log-Ok 'Bochs built. Binary at \\wsl$\Ubuntu-24.04\opt\bochs\bin\bochs'
Log-Ok 'Phase 8 done.'
