# Phase 9: generate the solution + vcxproj on first run, then build.
# The project files are not kept in-tree because the WDK property pages
# version strings are environment-sensitive; regenerating them makes the
# build portable between WDK revisions.

[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')] [string]$Configuration = 'Debug'
)

. (Join-Path $PSScriptRoot '_common.ps1')

Log-Info "Phase 9 - build ($Configuration)"

# Locate MSBuild from VS 2022.
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found; VS 2022 missing?' }
$vsRoot = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
if (-not $vsRoot) { throw 'MSBuild VS 2022 not found; re-run Phase 2.' }
$msbuild = Join-Path $vsRoot 'MSBuild\Current\Bin\MSBuild.exe'
if (-not (Test-Path $msbuild)) { throw "MSBuild.exe not found at $msbuild" }

$slnTemplate     = Join-Path $script:RepoRoot 'scripts\windows\templates\hyperviseur.sln.tmpl'
$drvProjTmpl     = Join-Path $script:RepoRoot 'scripts\windows\templates\driver.vcxproj.tmpl'
$cliProjTmpl     = Join-Path $script:RepoRoot 'scripts\windows\templates\hvctl.vcxproj.tmpl'

$projDir = Join-Path $script:BuildDir 'proj'
Ensure-Dir $projDir

Copy-Item $slnTemplate   (Join-Path $projDir 'hyperviseur.sln')   -Force
Copy-Item $drvProjTmpl   (Join-Path $projDir 'hyperviseur.vcxproj') -Force
Copy-Item $cliProjTmpl   (Join-Path $projDir 'hvctl.vcxproj')     -Force

Log-Info "msbuild /p:Configuration=$Configuration /p:Platform=x64"
& $msbuild (Join-Path $projDir 'hyperviseur.sln') `
    /nologo /m `
    /p:Configuration=$Configuration /p:Platform=x64 `
    /p:SignMode=TestSign /p:TestCertificate='HyperviseurTest'
if ($LASTEXITCODE -ne 0) {
    throw "MSBuild failed (exit $LASTEXITCODE)"
}

$sys  = Join-Path $script:BuildDir "x64\$Configuration\hyperviseur.sys"
$cli  = Join-Path $script:BuildDir "x64\$Configuration\hvctl.exe"
if ((Test-Path $sys) -and (Test-Path $cli)) {
    Log-Ok "built $sys"
    Log-Ok "built $cli"
} else {
    throw 'build succeeded but outputs missing; check MSBuild log'
}

Log-Ok 'Phase 9 done.'
