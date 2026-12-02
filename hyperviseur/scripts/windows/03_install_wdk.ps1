# Phase 3: install the Windows Driver Kit (matching Windows 11, 22H2+).
# Microsoft does not ship a stable winget package for WDK, so we grab the
# official MSI straight from go.microsoft.com and run it silently.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 3 - install WDK'

$wdkUrl = 'https://go.microsoft.com/fwlink/?linkid=2249371' # WDK for Win 11 22H2
$msi    = Join-Path $script:BuildDir 'wdk-setup.msi'

if (Test-Path 'C:\Program Files (x86)\Windows Kits\10\Include') {
    $wdkInc = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\Include' -Directory -ErrorAction SilentlyContinue |
              Where-Object { Test-Path (Join-Path $_.FullName 'km') } | Select-Object -First 1
    if ($wdkInc) {
        Log-Ok "WDK already installed (km headers at $($wdkInc.FullName))"
        exit 0
    }
}

Fetch-File $wdkUrl $msi

Log-Info 'running WDK installer (silent, may take 5-10 min)'
$proc = Start-Process -FilePath 'msiexec.exe' `
    -ArgumentList @('/i', "`"$msi`"", '/quiet', '/norestart', '/log', '"' + (Join-Path $script:BuildDir 'wdk-install.log') + '"') `
    -Wait -PassThru
if ($proc.ExitCode -ne 0 -and $proc.ExitCode -ne 3010) {
    throw "WDK installer failed with exit code $($proc.ExitCode). See build\wdk-install.log."
}

# Find and install the WDK.vsix for VS 2022 integration.
$kitsRoot = 'C:\Program Files (x86)\Windows Kits\10\Vsix'
$vsix = Get-ChildItem $kitsRoot -Recurse -Filter 'WDK.vsix' -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1
if ($vsix) {
    Log-Info "installing $($vsix.FullName) into VS 2022"
    $vsixInstaller = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\resources\app\ServiceHub\Services\Microsoft.VisualStudio.Setup.Service\VSIXInstaller.exe'
    if (-not (Test-Path $vsixInstaller)) {
        $vsixInstaller = (Get-ChildItem 'C:\Program Files*\Microsoft Visual Studio\2022' -Recurse -Filter 'VSIXInstaller.exe' -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
    }
    if ($vsixInstaller) {
        Start-Process -FilePath $vsixInstaller -ArgumentList @('/quiet', $vsix.FullName) -Wait
        Log-Ok 'WDK.vsix installed'
    } else {
        Log-Warn 'VSIXInstaller.exe not found, open WDK.vsix manually in VS once'
    }
} else {
    Log-Warn 'WDK.vsix not located; VS driver templates may be missing until manual install'
}

Log-Ok 'Phase 3 done.'
