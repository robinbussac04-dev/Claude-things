# Phase 6: generate a self-signed test cert and export the public .cer so
# the target VM can trust it.

. (Join-Path $PSScriptRoot '_common.ps1')
Assert-Admin

Log-Info 'Phase 6 - create test-sign certificate'

$cn   = 'CN=HyperviseurTest'
$cer  = Join-Path $script:SecretsDir 'hv-test.cer'
$pfx  = Join-Path $script:SecretsDir 'hv-test.pfx'

$existing = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $cn } | Select-Object -First 1
if (-not $existing) {
    $existing = New-SelfSignedCertificate `
        -Subject $cn `
        -Type CodeSigningCert `
        -KeyAlgorithm RSA -KeyLength 3072 `
        -HashAlgorithm SHA256 `
        -CertStoreLocation 'Cert:\CurrentUser\My' `
        -NotAfter (Get-Date).AddYears(3)
    Log-Ok "created cert thumbprint $($existing.Thumbprint)"
} else {
    Log-Ok "reusing cert thumbprint $($existing.Thumbprint)"
}

Export-Certificate -Cert $existing -FilePath $cer -Force | Out-Null
$pw = ConvertTo-SecureString -String 'hvtest' -Force -AsPlainText
Export-PfxCertificate -Cert $existing -FilePath $pfx -Password $pw -Force | Out-Null

Log-Ok "public cert at $cer"
Log-Ok "pfx (password hvtest) at $pfx"
Log-Ok 'Phase 6 done.'
