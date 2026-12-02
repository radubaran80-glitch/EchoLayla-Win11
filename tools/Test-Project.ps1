# Hardware-free verification. Does not rebuild/sign/install/load the driver.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Toolchain.ps1')
$tc = Get-EchoToolchain
$root = $tc.Root
$out = Join-Path $root 'build\validation'
[IO.Directory]::CreateDirectory($out) | Out-Null
$reportPath = Join-Path $out 'host-tests.json'
$report = [ordered]@{
    started_utc = [DateTime]::UtcNow.ToString('o')
    result = 'running'
    compiler = $tc.Compiler
    limits = 'No kernel runtime, DMA-provider fault injection, real Console communication, audio listening, or physical hardware validation. No signing, installation, or driver loading.'
}
function Save-Report { $report | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $reportPath -Encoding utf8 }
Save-Report
try {
    & (Join-Path $root 'tests\hardware\Run-HardwareTests.ps1')
    $report['hardware_suite'] = 'PASS: WDK /W4 /WX adapter, PortCls ABI static assertions, 19 generic units /W3 /WX, DMA arithmetic including 4 GiB boundaries and all 4096 offsets in the last addressable page.'
    $vc = Join-Path $root 'toolchain\vc\VC\Tools\MSVC\14.44.35207'
    $sdk = Join-Path $root 'toolchain\sdk\c\Include\10.0.26100.0'
    $sdkLib = Join-Path $root 'toolchain\sdk-x64\c'
    $results = [Collections.Generic.List[object]]::new()
    $tests = @(
        @{ Name = 'FormatPolicy'; Source = 'src\audio\FormatPolicyTests.cpp'; Header = 'src\audio\FormatPolicy.h' },
        @{ Name = 'ConsoleAbiBounds'; Source = 'tests\compat\BoundsTests.cpp'; Header = 'src\compat\EchoLegacyAbi.h' }
    )
    foreach ($test in $tests) {
        $source = Join-Path $root $test.Source
        $header = Join-Path $root $test.Header
        $exe = Join-Path $out ($test.Name + '.exe')
        $obj = Join-Path $out ($test.Name + '.obj')
        & $tc.Compiler /nologo /std:c++17 /EHsc /MT /W4 /WX "/I$vc\include" "/I$sdk\ucrt" "/Fo$obj" "/Fe$exe" $source /link /NODEFAULTLIB:OLDNAMES.lib "/LIBPATH:$vc\lib\x64" "/LIBPATH:$sdkLib\ucrt\x64" "/LIBPATH:$sdkLib\um\x64"
        if ($LASTEXITCODE -ne 0) { throw ('Compile failed: ' + $test.Name) }
        & $exe
        if ($LASTEXITCODE -ne 0) { throw ('Test failed: ' + $test.Name) }
        $results.Add([pscustomobject]@{
            name = $test.Name; result = 'PASS'; source = $source; header = $header
            source_sha256 = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant()
            header_sha256 = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash.ToLowerInvariant()
            coverage = 'Compile-time policy/boundary assertions and successful executable exit; no hardware.'
        })
        Write-Output ($test.Name + ' PASS')
    }
    $report['tests'] = $results.ToArray()
    $manifestPath = Join-Path $root 'build\driver\build-manifest.json'
    if (Test-Path -LiteralPath $manifestPath) {
        $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
        $state = Get-Content -LiteralPath (Join-Path $root 'build\driver\LAST-BUILD.json') -Raw | ConvertFrom-Json
        if ($state.state -ne 'succeeded') { throw 'Existing most-recent driver build failed; run Build-Driver.ps1 explicitly.' }
        $sourcePrefix = (Join-Path $root 'src') + '\'
        foreach ($record in $manifest.sources) {
            if ($record.source_path.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase) -and
                (Get-FileHash -LiteralPath $record.source_path -Algorithm SHA256).Hash -ine $record.sha256) {
                throw "Existing driver source snapshot is stale: $($record.source_path). Run Build-Driver.ps1 explicitly."
            }
        }
        $driver = Join-Path $root 'build\driver\EchoLayla.sys'
        $driverHash = (Get-FileHash -LiteralPath $driver -Algorithm SHA256).Hash.ToLowerInvariant()
        $artifacts = @($manifest.artifacts | Where-Object { [IO.Path]::GetFileName($_.path) -eq 'EchoLayla.sys' })
        if ($artifacts.Count -ne 1 -or $artifacts[0].sha256 -ine $driverHash) {
            throw 'Existing driver image differs from its successful build manifest.'
        }
        $report['existing_driver'] = [ordered]@{
            path = $driver; sha256 = $driverHash; source_snapshot = $manifest.source_snapshot
            source_drift_count = 0; rebuilt = $false
            validation = $manifest.validation
        }
    }
    $report['result'] = 'PASS'
    $report['finished_utc'] = [DateTime]::UtcNow.ToString('o')
    Save-Report
    Write-Output "PASS: aggregate report $reportPath"
} catch {
    $report['result'] = 'FAIL'
    $report['error'] = $_.Exception.Message
    $report['finished_utc'] = [DateTime]::UtcNow.ToString('o')
    Save-Report
    throw
}
