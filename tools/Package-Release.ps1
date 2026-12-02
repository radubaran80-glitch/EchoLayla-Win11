# SPDX-License-Identifier: GPL-2.0-or-later
# Produces local test-signed archives. Never installs/enrolls/enables anything.
[CmdletBinding()]
param([string]$Version = '0.1.0-alpha.1')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if ($Version -notmatch '^\d+\.\d+\.\d+-alpha\.\d+$') { throw 'Expected an explicit alpha version.' }
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$driverBuild = Join-Path $root 'build\driver'
$state = Get-Content -LiteralPath (Join-Path $driverBuild 'LAST-BUILD.json') -Raw | ConvertFrom-Json
if ($state.state -ne 'succeeded') { throw 'Most recent driver build did not succeed.' }
$manifest = Get-Content -LiteralPath (Join-Path $driverBuild 'build-manifest.json') -Raw | ConvertFrom-Json
$sourcePrefix = (Join-Path $root 'src') + '\'
foreach ($record in $manifest.sources) {
    if ($record.source_path.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase) -and
        (Get-FileHash -LiteralPath $record.source_path -Algorithm SHA256).Hash -ine $record.sha256) {
        throw "Source changed since driver build: $($record.source_path)"
    }
}
$unsigned = Join-Path $driverBuild 'EchoLayla.sys'
$record = @($manifest.artifacts | Where-Object { [IO.Path]::GetFileName($_.path) -eq 'EchoLayla.sys' })
if ($record.Count -ne 1 -or (Get-FileHash -LiteralPath $unsigned -Algorithm SHA256).Hash -ine $record[0].sha256) {
    throw 'Unsigned driver does not match the successful build manifest.'
}
# Rebuild the portable console from the current source, including its self-test.
& (Join-Path $PSScriptRoot 'Build-Console.ps1')
$dist = Join-Path $root ('dist\' + $Version)
$bundle = Join-Path $dist ('EchoLayla-Win11-' + $Version + '-x64-test-signed')
$portable = Join-Path $dist ('EchoConsole-' + $Version + '-portable-x64')
if ((Test-Path -LiteralPath $bundle) -or (Test-Path -LiteralPath $portable)) { throw 'Release staging already exists. Use a new alpha version or explicitly archive the prior staging.' }
foreach ($dir in @($bundle, (Join-Path $bundle 'driver'), (Join-Path $bundle 'console'), (Join-Path $bundle 'licenses'), $portable)) {
    [IO.Directory]::CreateDirectory($dir) | Out-Null
}
Copy-Item -LiteralPath $unsigned -Destination (Join-Path $bundle 'driver\EchoLayla.sys')
Copy-Item -LiteralPath (Join-Path $root 'package\EchoLayla.inf') -Destination (Join-Path $bundle 'driver')
foreach ($dir in @((Join-Path $bundle 'console'), $portable)) {
    Copy-Item -LiteralPath (Join-Path $root 'build\ui\EchoConsole.exe'), (Join-Path $root 'build\ui\EchoConsole.exe.config') -Destination $dir
    Copy-Item -LiteralPath (Join-Path $root 'LICENSE'), (Join-Path $root 'THIRD-PARTY-NOTICES.md') -Destination $dir
}
Copy-Item -LiteralPath (Join-Path $root 'LICENSE'), (Join-Path $root 'THIRD-PARTY-NOTICES.md') -Destination $bundle
Copy-Item -LiteralPath (Join-Path $root 'licenses\LGPL-2.1.txt') -Destination (Join-Path $bundle 'licenses')
Copy-Item -LiteralPath (Join-Path $root 'docs\TESTING.md') -Destination (Join-Path $bundle 'READ-BEFORE-INSTALLING.md')
@'
Echo Console experimental / Windows 11 x64
Run EchoConsole.exe. No installation or administrator access is required.
The card may be absent; no values are simulated and no mixer setting is written on startup.
Implemented controls: physical output gain/mute and sample-rate display.
Audio hardware and original-console compatibility have not been tested.
Source and limitations: https://github.com/radubaran80-glitch/EchoLayla-Win11
'@ | Set-Content -LiteralPath (Join-Path $portable 'README.txt') -Encoding utf8

$signing = Join-Path $root ('build\signing\' + $Version)
[IO.Directory]::CreateDirectory($signing) | Out-Null
$pfx = Join-Path $signing 'development-private.pfx'
$cer = Join-Path $bundle 'EchoLayla-Development.cer'
if (!(Test-Path -LiteralPath $pfx)) {
    $rsa = [Security.Cryptography.RSA]::Create(3072)
    $request = [Security.Cryptography.X509Certificates.CertificateRequest]::new(
        'CN=EchoLayla Community Development (NOT production)', $rsa,
        [Security.Cryptography.HashAlgorithmName]::SHA256, [Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $usage = [Security.Cryptography.OidCollection]::new()
    [void]$usage.Add([Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.3'))
    $request.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($usage, $false))
    $request.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new([Security.Cryptography.X509Certificates.X509KeyUsageFlags]::DigitalSignature, $true))
    $certificate = $request.CreateSelfSigned([DateTimeOffset]::UtcNow.AddDays(-1), [DateTimeOffset]::UtcNow.AddYears(1))
    [IO.File]::WriteAllBytes($pfx, $certificate.Export([Security.Cryptography.X509Certificates.X509ContentType]::Pfx, ''))
    [IO.File]::WriteAllBytes($cer, $certificate.Export([Security.Cryptography.X509Certificates.X509ContentType]::Cert))
    $certificate.Dispose(); $rsa.Dispose()
} else {
    $certificate = [Security.Cryptography.X509Certificates.X509Certificate2]::new($pfx, '', [Security.Cryptography.X509Certificates.X509KeyStorageFlags]::EphemeralKeySet)
    [IO.File]::WriteAllBytes($cer, $certificate.Export([Security.Cryptography.X509Certificates.X509ContentType]::Cert))
    $certificate.Dispose()
}
$signTool = Join-Path $root 'toolchain\sdk\c\bin\10.0.26100.0\x64\signtool.exe'
$inf2cat = Join-Path $root 'toolchain\wdk\c\bin\10.0.26100.0\x86\Inf2Cat.exe'
$infverif = Join-Path $root 'toolchain\wdk\c\tools\10.0.26100.0\x64\infverif.exe'
$driver = Join-Path $bundle 'driver'
& $infverif /w /v (Join-Path $driver 'EchoLayla.inf')
if ($LASTEXITCODE -ne 0) { throw 'INF validation failed.' }
& $signTool sign /fd SHA256 /f $pfx (Join-Path $driver 'EchoLayla.sys')
if ($LASTEXITCODE -ne 0) { throw 'Development signing of SYS failed.' }
& $inf2cat "/driver:$driver" /os:10_CO_X64,10_NI_X64,10_GE_X64 /verbose
if ($LASTEXITCODE -ne 0) { throw 'Catalog validation/generation failed.' }
& $signTool sign /fd SHA256 /f $pfx (Join-Path $driver 'EchoLayla.cat')
if ($LASTEXITCODE -ne 0) { throw 'Development signing of CAT failed.' }
$publicCert = [Security.Cryptography.X509Certificates.X509Certificate2]::new($cer)
$signatures = foreach ($name in @('EchoLayla.sys','EchoLayla.cat')) {
    $sig = Get-AuthenticodeSignature -LiteralPath (Join-Path $driver $name)
    if (!$sig.SignerCertificate -or $sig.SignerCertificate.Thumbprint -ne $publicCert.Thumbprint -or
        $sig.Status -eq 'HashMismatch' -or $sig.Status -eq 'NotSigned') { throw "Invalid development signature: $name" }
    [ordered]@{file=$name;status=$sig.Status.ToString();status_message=$sig.StatusMessage;signer=$sig.SignerCertificate.Subject;thumbprint=$sig.SignerCertificate.Thumbprint}
}
$publicCert.Dispose()
$verification = [ordered]@{
    version=$Version;hardware_tested=$false;production_signed=$false;test_certificate_enrolled=$false
    scope='Stereo analog 1-2, polling WaveRT, 44100/48000, PCM16 or 24 valid bits in PCM32. ASIO not implemented.'
    built_utc=$state.finished_utc;compiler=$manifest.compiler_version;wdk_package=$manifest.kit_version
    upstream_commit=$manifest.upstream_commit;signatures=@($signatures)
    validation='Compilation, x64/native/NX/ASLR/no-WX image checks, INF/Inf2Cat and disconnected UI self-test. No driver loading or hardware test.'
}
$verification | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $bundle 'VERIFICATION.json') -Encoding utf8
foreach ($dir in @($bundle, $portable)) {
    "Corresponding source: https://github.com/radubaran80-glitch/EchoLayla-Win11/tree/v$Version`nThe matching source archive is available with this release. Firmware notices are preserved in that source." |
        Set-Content -LiteralPath (Join-Path $dir 'SOURCE.txt') -Encoding utf8
    $entries = Get-ChildItem -LiteralPath $dir -File -Recurse | ForEach-Object {
        ((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + $_.FullName.Substring($dir.Length + 1).Replace('\','/'))
    }
    $entries | Set-Content -LiteralPath (Join-Path $dir 'SHA256SUMS.txt') -Encoding utf8
    Compress-Archive -LiteralPath $dir -DestinationPath ($dir + '.zip') -CompressionLevel Optimal
}
Get-ChildItem -LiteralPath $dist -Filter '*.zip' | ForEach-Object {
    ((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + $_.Name)
} | Set-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt') -Encoding utf8
Write-Output "Prepared TEST-SIGNED, HARDWARE-UNTESTED archives: $dist"
