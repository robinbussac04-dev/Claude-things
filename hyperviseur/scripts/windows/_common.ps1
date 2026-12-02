# Shared helpers for the setup scripts. Dot-source: . .\_common.ps1

$ErrorActionPreference = 'Stop'
$script:RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$script:SecretsDir = Join-Path $script:RepoRoot 'secrets'
$script:BuildDir   = Join-Path $script:RepoRoot 'build'

function Log-Info($msg)  { Write-Host "[hv] $msg" -ForegroundColor Cyan }
function Log-Ok($msg)    { Write-Host "[hv] $msg" -ForegroundColor Green }
function Log-Warn($msg)  { Write-Host "[hv] $msg" -ForegroundColor Yellow }
function Log-Error($msg) { Write-Host "[hv] $msg" -ForegroundColor Red }

function Assert-Admin {
    $wi = [Security.Principal.WindowsIdentity]::GetCurrent()
    $wp = New-Object Security.Principal.WindowsPrincipal($wi)
    if (-not $wp.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'This script must run as Administrator.'
    }
}

function Assert-X64 {
    if ([Environment]::Is64BitOperatingSystem -ne $true) {
        throw 'This project only supports x64.'
    }
}

function Ensure-Dir($path) {
    if (-not (Test-Path $path)) {
        New-Item -ItemType Directory -Path $path -Force | Out-Null
    }
}

function Winget-Install($id, [string[]]$extraArgs = @()) {
    Log-Info "winget install $id"
    $args = @('install', '--id', $id, '--exact',
              '--accept-package-agreements',
              '--accept-source-agreements',
              '--silent')
    $args += $extraArgs
    $proc = Start-Process -FilePath 'winget' -ArgumentList $args -NoNewWindow -Wait -PassThru
    # winget returns 0 on install, APPINSTALLER_CLI_ERROR_UPDATE_NOT_APPLICABLE (0x8A15002B)
    # or a few other no-op codes when already installed. Treat those as success.
    $ok = @(0, 0x8A15002B, -1978335189, -1978335153)
    if ($ok -notcontains $proc.ExitCode) {
        throw "winget install $id failed with exit code $($proc.ExitCode)"
    }
}

function Is-Installed($displayNameLike) {
    $paths = @(
        'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
        'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*',
        'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*'
    )
    foreach ($p in $paths) {
        $hits = Get-ItemProperty -Path $p -ErrorAction SilentlyContinue |
                Where-Object { $_.DisplayName -like $displayNameLike }
        if ($hits) { return $true }
    }
    return $false
}

function Fetch-File($url, $out) {
    Log-Info "download $url"
    Ensure-Dir (Split-Path $out -Parent)
    # BITS first, fall back to Invoke-WebRequest.
    try {
        Start-BitsTransfer -Source $url -Destination $out -ErrorAction Stop
    } catch {
        Invoke-WebRequest -Uri $url -OutFile $out -UseBasicParsing
    }
}

Ensure-Dir $script:SecretsDir
Ensure-Dir $script:BuildDir
