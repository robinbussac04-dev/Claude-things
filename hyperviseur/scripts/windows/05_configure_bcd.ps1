# Phase 5: enable test signing and kernel network debugging on this box.
# Writes the debug key to .\secrets\kdnet.key so Phase 10 can share it with
# the target VM. A reboot is required after this script.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 5 - configure BCD'

bcdedit /set testsigning on   | Out-Null
bcdedit /set debug on          | Out-Null

# A random 32-char key, dot-separated to match kdnet's expected format.
function New-KdnetKey {
    $parts = 1..4 | ForEach-Object {
        -join ((48..57) + (97..122) | Get-Random -Count 8 | ForEach-Object { [char]$_ })
    }
    return ($parts -join '.')
}

$keyFile = Join-Path $script:SecretsDir 'kdnet.key'
if (-not (Test-Path $keyFile)) {
    $k = New-KdnetKey
    $k | Out-File -FilePath $keyFile -Encoding ASCII -NoNewline
    Log-Ok "kdnet key generated at $keyFile"
} else {
    $k = (Get-Content $keyFile -Raw).Trim()
    Log-Ok "kdnet key reused from $keyFile"
}

# Pick a non-link-local IPv4 of this host for the target VM to reach.
$hostIp = (Get-NetIPAddress -AddressFamily IPv4 -PrefixOrigin Dhcp,Manual -ErrorAction SilentlyContinue |
           Where-Object { $_.IPAddress -notlike '169.254.*' -and $_.InterfaceAlias -notlike '*Loopback*' } |
           Select-Object -First 1).IPAddress
if (-not $hostIp) { $hostIp = '192.168.1.1' }

bcdedit /dbgsettings net hostip:$hostIp port:50000 key:$k | Out-Null
Log-Ok "bcdedit dbgsettings: net $hostIp:50000"

Write-Host ''
Write-Host "Target VM should run, as admin, in its own guest OS:" -ForegroundColor Yellow
Write-Host "  bcdedit /set testsigning on"                             -ForegroundColor Yellow
Write-Host "  bcdedit /set debug on"                                   -ForegroundColor Yellow
Write-Host "  bcdedit /dbgsettings net hostip:$hostIp port:50000 key:$k" -ForegroundColor Yellow
Write-Host ''
Log-Warn 'REBOOT REQUIRED on the dev host before kernel debug becomes active.'
Log-Ok 'Phase 5 done.'
