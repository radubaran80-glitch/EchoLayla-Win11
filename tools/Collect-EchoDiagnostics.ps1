#requires -Version 5.1
<#
Read-only collection for Echo 3G and its PCI bridge.
Only writes reports beneath OutputRoot. Does not install, remove, configure,
restart or load drivers; does not change security or audio settings.
#>
[CmdletBinding()]
param([string]$OutputRoot = (Join-Path $PSScriptRoot '..\diagnostics'))

$ErrorActionPreference = 'Stop'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$destination = Join-Path ([IO.Path]::GetFullPath($OutputRoot)) $stamp
New-Item -ItemType Directory -Path $destination | Out-Null
$errorsFound = New-Object System.Collections.Generic.List[string]
$snapshot = [ordered]@{
    CollectedAt = (Get-Date).ToString('o')
    Scope = 'Echo 3G PCI device, ASMedia bridge, installed Echo files and matching events'
    ReadOnly = $true
    AudioTestPerformed = $false
    OS = $null
    EchoAndBridgeRegistry = @()
    PresentDevices = $null
    InstalledFiles = @()
    AsioRegistrations = @()
    CodeIntegrityEvents = @()
    CodeIntegrityQueryStatus = 'NotRun'
    Errors = @()
}

try {
    $os = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
    $snapshot.OS = [ordered]@{
        DisplayVersion=$os.DisplayVersion; Build=$os.CurrentBuild; UBR=$os.UBR
        Is64BitOS=[Environment]::Is64BitOperatingSystem
        Note='Registry ProductName is deliberately omitted; it can retain Windows 10 on Windows 11.'
    }
} catch { $errorsFound.Add('OS: ' + $_.Exception.Message) }

$ids = New-Object System.Collections.Generic.List[string]
try {
    $pciRoot = 'HKLM:\SYSTEM\CurrentControlSet\Enum\PCI'
    foreach ($device in Get-ChildItem -LiteralPath $pciRoot) {
        if ($device.PSChildName -notmatch '^(VEN_1057&DEV_3410|VEN_1B21&DEV_1080)') { continue }
        foreach ($instance in Get-ChildItem -LiteralPath $device.PSPath) {
            $v = Get-ItemProperty -LiteralPath $instance.PSPath
            $instanceId = 'PCI\' + $device.PSChildName + '\' + $instance.PSChildName
            $ids.Add($instanceId)
            $snapshot.EchoAndBridgeRegistry += [ordered]@{
                InstanceId=$instanceId; HardwareId=@($v.HardwareID)
                Description=$v.DeviceDesc; Service=$v.Service; DriverKey=$v.Driver
                Location=$v.LocationInformation; ConfigFlags=$v.ConfigFlags
                Note='Registry entries can describe disconnected hardware; not evidence of presence.'
            }
        }
    }
} catch { $errorsFound.Add('PCI registry: ' + $_.Exception.Message) }

$pnputil = Join-Path $env:SystemRoot 'System32\pnputil.exe'
$index = 0
foreach ($instanceId in $ids) {
    $index++
    try {
        $result = & $pnputil /enum-devices /instanceid $instanceId /deviceids /relations /drivers 2>&1
        $returnCode = $LASTEXITCODE
        @(('Instance: ' + $instanceId), ('Exit code: ' + $returnCode), '') + $result |
            Out-File -LiteralPath (Join-Path $destination ('device-{0:D2}.txt' -f $index)) -Encoding utf8
        if ($returnCode -ne 0) { $errorsFound.Add('PnPUtil returned ' + $returnCode + ' for ' + $instanceId) }
    } catch { $errorsFound.Add('PnPUtil: ' + $_.Exception.Message) }
}

try {
    $snapshot.PresentDevices = @(Get-PnpDevice -PresentOnly -ErrorAction Stop |
        Where-Object { $_.InstanceId -match '^PCI\\VEN_(1057&DEV_3410|1B21&DEV_1080)' } |
        Select-Object Status,Class,FriendlyName,InstanceId)
} catch {
    $errorsFound.Add('Presence query unavailable; inspect PnPUtil reports: ' + $_.Exception.Message)
}

foreach ($path in @(
    (Join-Path $env:SystemRoot 'System32\drivers\echo3g.sys'),
    (Join-Path $env:SystemRoot 'System32\ASIOEchoPCI.dll'),
    (Join-Path $env:SystemRoot 'SysWOW64\ASIOEchoPCI.dll')
)) {
    try {
        if (Test-Path -LiteralPath $path) {
            $file = Get-Item -LiteralPath $path
            $sig = Get-AuthenticodeSignature -LiteralPath $path
            $snapshot.InstalledFiles += [ordered]@{
                Path=$path; Length=$file.Length; Version=$file.VersionInfo.FileVersion
                SHA256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
                AuthenticodeStatus=$sig.Status.ToString()
                Signer=if ($sig.SignerCertificate) {$sig.SignerCertificate.Subject} else {$null}
                Note='Authenticode verification is not proof of kernel acceptance, HVCI or audio function.'
            }
        }
    } catch { $errorsFound.Add('File inspection: ' + $_.Exception.Message) }
}

foreach ($base in @('HKLM:\SOFTWARE\ASIO','HKLM:\SOFTWARE\WOW6432Node\ASIO')) {
    try {
        if (-not (Test-Path -LiteralPath $base)) { continue }
        foreach ($key in Get-ChildItem -LiteralPath $base) {
            if ($key.PSChildName -notmatch 'Echo') { continue }
            $entry = Get-ItemProperty -LiteralPath $key.PSPath
            $snapshot.AsioRegistrations += [ordered]@{
                RegistryPath=$key.Name; CLSID=$entry.CLSID; Description=$entry.Description
            }
        }
    } catch { $errorsFound.Add('ASIO registry: ' + $_.Exception.Message) }
}

try {
    $events = @(Get-WinEvent -FilterHashtable @{
        LogName='Microsoft-Windows-CodeIntegrity/Operational'
        StartTime=(Get-Date).AddDays(-14)
    } -MaxEvents 2000 -ErrorAction Stop)
    $snapshot.CodeIntegrityEvents = @($events |
        Where-Object { $_.Message -match 'echo3g\.sys|ASIOEchoPCI|Console4\.exe' } |
        Select-Object TimeCreated,Id,LevelDisplayName,Message)
    $snapshot.CodeIntegrityQueryStatus = 'CompleteWithinLimit'
} catch {
    if ($_.FullyQualifiedErrorId -match 'NoMatchingEventsFound') {
        $snapshot.CodeIntegrityQueryStatus = 'NoEventsInWindow'
    } else {
        $snapshot.CodeIntegrityQueryStatus = 'Failed'
        $errorsFound.Add('Code Integrity (bounded to 14 days / 2000 events): ' + $_.Exception.Message)
    }
}

$snapshot.Errors = @($errorsFound.ToArray())
$snapshot | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $destination 'diagnostics.json') -Encoding utf8
$summary = @(
    'Echo Layla 3G - read-only diagnostics',
    'No audio test was performed.',
    ('Registry instances: ' + $ids.Count),
    ('Presence result: ' + $(if ($null -eq $snapshot.PresentDevices) {'unknown; inspect device reports'} else { [string]@($snapshot.PresentDevices).Count })),
    ('Collection errors: ' + $errorsFound.Count),
    'An empty event list does not prove a driver is compatible.',
    ('Reports: ' + $destination)
)
$summary | Set-Content -LiteralPath (Join-Path $destination 'summary.txt') -Encoding utf8
$summary
