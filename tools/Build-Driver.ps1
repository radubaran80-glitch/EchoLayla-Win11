# Builds an unsigned experimental x64 kernel driver. Never signs, installs or loads it.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Toolchain.ps1')
$tc = Get-EchoToolchain
$root = $tc.Root
$buildRoot = Join-Path $root 'build\driver'
$attempt = Join-Path $buildRoot ('attempt-' + [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$snapshot = Join-Path $attempt 'source'
$objects = Join-Path $attempt 'objects'
[IO.Directory]::CreateDirectory($objects) | Out-Null
[IO.Directory]::CreateDirectory($snapshot) | Out-Null
$statePath = Join-Path $buildRoot 'LAST-BUILD.json'
$state = [ordered]@{
    started_utc = [DateTime]::UtcNow.ToString('o')
    state = 'running'
    attempt_directory = $attempt
    source_snapshot = $snapshot
    unsigned = $true
    installed = $false
    message = 'Build in progress; existing top-level artifacts may be from an earlier successful build.'
}
function Save-BuildState { $state | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $statePath -Encoding utf8 }
Save-BuildState

try {
    # Compile a stable copy, so PDB paths and manifest identify the exact sources
    # even if another task edits the working source during this build.
    $sourceRecords = [Collections.Generic.List[object]]::new()
    $sourceRoot = Join-Path $root 'src'
    foreach ($file in Get-ChildItem -LiteralPath $sourceRoot -File -Recurse | Where-Object {
        $_.FullName -notmatch '[\\/]\.build[\\/]' -and $_.Extension -in @('.cpp','.h','.hpp','.c','.cs','.ps1','.md')
    }) {
        $relative = $file.FullName.Substring($sourceRoot.Length + 1)
        $target = Join-Path $snapshot ('src\' + $relative)
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
        $bytes = [IO.File]::ReadAllBytes($file.FullName)
        [IO.File]::WriteAllBytes($target, $bytes)
        $sourceRecords.Add([pscustomobject]@{
            source_path = $file.FullName; snapshot_path = $target
            sha256 = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
        })
    }
    $generic = Join-Path $snapshot 'generic'
    & (Join-Path $root 'src\hardware\Patch-Generic.ps1') -DestinationDirectory $generic
    $provenance = Get-Content -LiteralPath (Join-Path $root 'reference\haiku\PROVENANCE.json') -Raw | ConvertFrom-Json
    foreach ($file in $provenance.files | Where-Object { $_.path.StartsWith('generic/') }) {
        $target = Join-Path $generic $file.path.Substring('generic/'.Length)
        $sourceRecords.Add([pscustomobject]@{
            source_path = Join-Path $root ('reference\haiku\' + $file.path)
            source_sha256 = $file.sha256; snapshot_path = $target
            sha256 = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
        })
    }
    $genericNames = @('C3g', 'C3gDco', 'CChannelMask', 'CDaffyDuck', 'CDspCommObject',
        'CDspCommObjectVmixer', 'CEchoGals', 'CEchoGals_info', 'CEchoGals_midi',
        'CEchoGals_mixer', 'CEchoGals_power', 'CEchoGals_transport', 'CEchoGalsMTC',
        'CEchoGalsVmixer', 'CLineLevel', 'CMidiInQ', 'CMonitorCtrl', 'CMtcSync', 'CPipeOutCtrl')
    $units = [Collections.Generic.List[object]]::new()
    foreach ($name in $genericNames) {
        $units.Add([pscustomobject]@{ name = 'generic_' + $name; path = Join-Path $generic ($name + '.cpp'); generic = $true })
    }
    foreach ($relative in @('hardware\OsSupportWDM.cpp', 'compat\EchoLegacyIoctl.cpp',
                           'audio\EchoWaveRT.cpp', 'EchoBackend.cpp', 'driver\Driver.cpp')) {
        $name = 'project_' + [IO.Path]::ChangeExtension($relative, '').TrimEnd('.').Replace('\', '_')
        $units.Add([pscustomobject]@{ name = $name; path = Join-Path $snapshot ('src\' + $relative); generic = $false })
    }
    $includeFlags = @($tc.IncludeDirectories | ForEach-Object { '/I' + $_ })
    $includeFlags += @("/I$snapshot\src\hardware", "/I$snapshot\src", "/external:I$generic",
        '/external:W0', "/I$generic\DSP", "/I$generic\ASIC")
    $commonFlags = @('/nologo', '/c', '/std:c++17', '/kernel', '/O2', '/Oi', '/GS',
        '/guard:cf', '/Z7', '/Zl', '/FC', '/GR-', '/EHs-c-', '/Zc:throwingNew-',
        '/Zc:inline', '/volatile:ms', '/D_AMD64_', '/DAMD64', '/D_WIN64',
        '/D_WIN32_WINNT=0x0A00', '/DWINVER=0x0A00', '/DNTDDI_VERSION=0x0A00000C',
        '/DECHO_WDM', '/DECHO3G_FAMILY', '/DAUTO_DUCK_ALLOCATE', '/DDBG=0', '/DNDEBUG',
        '/DECHO_DRIVER_VERSION_MAJOR=0', '/DECHO_DRIVER_VERSION_MINOR=1', '/DECHO_DRIVER_VERSION_PATCH=0')
    $manifest = [ordered]@{
        started_utc = $state.started_utc; upstream_commit = $provenance.commit
        compiler = $tc.Compiler; compiler_version = $tc.CompilerVersion
        kit_version = $tc.KitPackageVersion; source_snapshot = $snapshot
        common_compile_flags = $commonFlags; include_flags = $includeFlags
        sources = $sourceRecords.ToArray(); translation_units = $units.ToArray()
        source_patch_manifest = Join-Path $generic 'WINDOWS-PATCHES.json'
        tool_hashes = @(@($tc.Compiler, $tc.Linker) | ForEach-Object {
            [pscustomobject]@{ path = $_; sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() }
        })
    }
    $manifestPath = Join-Path $attempt 'build-manifest.json'
    $manifest | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $manifestPath -Encoding utf8
    $failed = [Collections.Generic.List[string]]::new()
    $objectFiles = [Collections.Generic.List[string]]::new()
    foreach ($unit in $units) {
        if (!(Test-Path -LiteralPath $unit.path)) {
            Write-Output "MISSING SOURCE: $($unit.path)"
            $failed.Add($unit.name)
            continue
        }
        $object = Join-Path $objects ($unit.name + '.obj')
        $warningFlags = if ($unit.generic) { @('/W3', '/WX', '/D_CRT_SECURE_NO_WARNINGS') } else { @('/W4', '/WX') }
        $compilerOutput = @(& $tc.Compiler @commonFlags @includeFlags @warningFlags "/Fo$object" $unit.path 2>&1)
        $compilerExit = $LASTEXITCODE
        $logPath = Join-Path $attempt ($unit.name + '.log')
        $compilerOutput | Set-Content -LiteralPath $logPath -Encoding utf8
        $compilerOutput | Select-Object -First 14 | Write-Output
        if ($compilerOutput.Count -gt 14) { Write-Output "More compiler output in $logPath" }
        if ($compilerExit -ne 0) { $failed.Add($unit.name) } else { $objectFiles.Add($object) }
    }
    if ($failed.Count -ne 0) { throw ('Compilation failed or missing source: ' + ($failed -join ', ')) }

    $sys = Join-Path $attempt 'EchoLayla.sys'
    $pdb = Join-Path $attempt 'EchoLayla.pdb'
    $map = Join-Path $attempt 'EchoLayla.map'
    $linkFlags = @('/NOLOGO', '/DRIVER', '/SUBSYSTEM:NATIVE,10.00', '/MACHINE:X64',
        '/ENTRY:GsDriverEntry', '/NODEFAULTLIB', '/INCREMENTAL:NO', '/DYNAMICBASE',
        '/NXCOMPAT', '/GUARD:CF', '/OPT:REF', '/OPT:ICF', '/RELEASE', '/DEBUG:FULL',
        "/OUT:$sys", "/PDB:$pdb", '/PDBALTPATH:EchoLayla.pdb', "/MAP:$map", "/LIBPATH:$($tc.KernelLibraryDirectory)")
    & $tc.Linker @linkFlags @objectFiles @($tc.KernelLibraries) 2>&1 |
        Tee-Object -FilePath (Join-Path $attempt 'link.log')
    if ($LASTEXITCODE -ne 0) { throw 'Kernel driver link failed; see link.log.' }
    $pe = [IO.File]::ReadAllBytes($sys)
    $offset = [BitConverter]::ToInt32($pe, 0x3c)
    $machine = [BitConverter]::ToUInt16($pe, $offset + 4)
    $optional = $offset + 24
    $magic = [BitConverter]::ToUInt16($pe, $optional)
    $subsystem = [BitConverter]::ToUInt16($pe, $optional + 68)
    $dllCharacteristics = [BitConverter]::ToUInt16($pe, $optional + 70)
    if ($machine -ne 0x8664 -or $magic -ne 0x20b -or $subsystem -ne 1 -or
        ($dllCharacteristics -band 0x4140) -ne 0x4140) {
        throw 'Linked PE failed x64/native/NX/ASLR/CFG checks.'
    }
    if ([BitConverter]::ToUInt32($pe, $optional + 148) -ne 0) {
        throw 'Unexpected certificate directory: this build must remain unsigned.'
    }
    $sections = [BitConverter]::ToUInt16($pe, $offset + 6)
    $sectionTable = $optional + [BitConverter]::ToUInt16($pe, $offset + 20)
    for ($index = 0; $index -lt $sections; ++$index) {
        $characteristics = [BitConverter]::ToUInt32($pe, $sectionTable + $index * 40 + 36)
        if (($characteristics -band 0xA0000000L) -eq 0xA0000000L) {
            throw 'Linked image contains a writable executable section.'
        }
    }
    $inspection = @(& $tc.Dumpbin /nologo /headers /imports /loadconfig $sys)
    $inspection | Set-Content -LiteralPath (Join-Path $attempt 'pe-inspection.txt') -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw 'PE inspection failed.' }
    $importModules = @($inspection | ForEach-Object {
        if ($_ -match '^\s{4}([A-Za-z0-9_.-]+\.(?:sys|exe|dll))\s*$') { $Matches[1] }
    } | Sort-Object -Unique)
    $allowedImports = @('ntoskrnl.exe', 'HAL.dll', 'portcls.sys', 'ks.sys')
    if ($importModules.Count -eq 0 -or @($importModules | Where-Object { $_ -notin $allowedImports }).Count -ne 0) {
        throw ('Unexpected image imports: ' + ($importModules -join ', '))
    }
    $manifest['link_flags'] = $linkFlags
    $manifest['kernel_libraries'] = @($tc.KernelLibraries | ForEach-Object {
        $path = Join-Path $tc.KernelLibraryDirectory $_
        [pscustomobject]@{ path = $path; sha256 = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    })
    $manifest['artifacts'] = @(@($sys, $pdb, $map) | ForEach-Object {
        [pscustomobject]@{ path = $_; bytes = (Get-Item -LiteralPath $_).Length
            sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() }
    })
    $manifest['import_modules'] = $importModules
    $manifest['validation'] = 'Compiled and linked only; x64/native/NX/ASLR/CFG/no-WX and kernel-only imports verified. Unsigned, uninstalled, no hardware test.'
    $manifest | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $manifestPath -Encoding utf8
    foreach ($name in @('EchoLayla.sys', 'EchoLayla.pdb', 'EchoLayla.map', 'build-manifest.json', 'pe-inspection.txt')) {
        Copy-Item -LiteralPath (Join-Path $attempt $name) -Destination (Join-Path $buildRoot $name) -Force
    }
    $state['state'] = 'succeeded'
    $state['message'] = 'Unsigned x64 kernel driver compiled and linked. No installation or hardware validation.'
    $state['driver_path'] = Join-Path $buildRoot 'EchoLayla.sys'
    $state['manifest_path'] = Join-Path $buildRoot 'build-manifest.json'
    $state['finished_utc'] = [DateTime]::UtcNow.ToString('o')
    Save-BuildState
    Write-Output "Built unsigned driver: $($state.driver_path)"
    Write-Output "Exact source snapshot: $snapshot"
    Write-Output "Manifest: $($state.manifest_path)"
} catch {
    $state['state'] = 'failed'
    $state['message'] = $_.Exception.Message
    $state['finished_utc'] = [DateTime]::UtcNow.ToString('o')
    Save-BuildState
    throw
}
