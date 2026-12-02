[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$metadata = Get-Content -LiteralPath (Join-Path $root 'UPSTREAM-METADATA.json') -Raw | ConvertFrom-Json
$byPath = @{}
$byName = @{}
foreach ($f in $metadata.files) {
    if ($f.type -eq 'file') {
        $byPath[$f.path] = $f
        $byName[[IO.Path]::GetFileName($f.path)] = $f.path
    }
}
$queue = [Collections.Generic.Queue[string]]::new()
@(
'3g/Jamfile',
'generic/C3g.cpp','generic/C3gDco.cpp','generic/CChannelMask.cpp',
'generic/CDaffyDuck.cpp','generic/CDspCommObject.cpp','generic/CDspCommObjectVmixer.cpp',
'generic/CEchoGals.cpp','generic/CEchoGals_info.cpp','generic/CEchoGals_midi.cpp',
'generic/CEchoGals_mixer.cpp','generic/CEchoGals_power.cpp','generic/CEchoGals_transport.cpp',
'generic/CEchoGalsMTC.cpp','generic/CEchoGalsVmixer.cpp','generic/CLineLevel.cpp',
'generic/CMidiInQ.cpp','generic/CMonitorCtrl.cpp','generic/CMtcSync.cpp',
'generic/CPipeOutCtrl.cpp','generic/OsSupportBeOS.cpp','generic/OsSupportBeOS.h',
'generic/OsSupport.h','generic/family.h','generic/license.txt',
'generic/DSP/Echo3gDSP.c','generic/DSP/LoaderDSP.c','generic/ASIC/3G_ASIC.c'
) | ForEach-Object { $queue.Enqueue($_) }
$seen = @{}
$missing = [Collections.Generic.List[object]]::new()
$records = [Collections.Generic.List[object]]::new()
while ($queue.Count -gt 0) {
    $relative = $queue.Dequeue()
    if ($seen.ContainsKey($relative)) { continue }
    $seen[$relative] = $true
    if (-not $byPath.ContainsKey($relative)) { throw "No pinned metadata: $relative" }
    $meta = $byPath[$relative]
    $local = Join-Path $root $relative
    $parent = Split-Path -Parent $local
    [void][IO.Directory]::CreateDirectory($parent)
    $url = 'https://raw.githubusercontent.com/haiku/haiku/' + $metadata.commit + '/' + $metadata.upstreamSubtree + '/' + $relative
    if (-not (Test-Path -LiteralPath $local)) {
        Invoke-WebRequest -Uri $url -OutFile $local -TimeoutSec 30 -UseBasicParsing
    }
    $bytes = [IO.File]::ReadAllBytes($local)
    $header = [Text.Encoding]::ASCII.GetBytes('blob ' + $bytes.Length + [char]0)
    $all = [byte[]]::new($header.Length + $bytes.Length)
    [Array]::Copy($header,0,$all,0,$header.Length)
    [Array]::Copy($bytes,0,$all,$header.Length,$bytes.Length)
    $sha1 = [Security.Cryptography.SHA1]::Create()
    try { $blob = [BitConverter]::ToString($sha1.ComputeHash($all)).Replace('-','').ToLowerInvariant() } finally { $sha1.Dispose() }
    if ($blob -ne $meta.sha -or $bytes.Length -ne $meta.size) { throw "Upstream blob mismatch: $relative" }
    $records.Add([pscustomobject][ordered]@{
        path=$relative; bytes=$bytes.Length; git_blob_sha1=$blob
        sha256=(Get-FileHash -LiteralPath $local -Algorithm SHA256).Hash.ToLowerInvariant()
        source_url=$url; unmodified=$true
    })
    $content = [Text.Encoding]::UTF8.GetString($bytes)
    foreach ($match in [regex]::Matches($content, '(?m)^\s*#\s*include\s+"([^"]+)"')) {
        $include = $match.Groups[1].Value
        if ($byName.ContainsKey($include)) {
            $queue.Enqueue($byName[$include])
        } else {
            $missing.Add([pscustomobject][ordered]@{from=$relative;include=$include;note='Conditional/system/OS wrapper dependency; not present in the selected upstream generic subtree.'})
        }
    }
}
$manifest = [ordered]@{
    repository='https://github.com/haiku/haiku'
    commit=$metadata.commit
    acquired_utc=[DateTime]::UtcNow.ToString('o')
    purpose='Unmodified 3G hardware-core reference; not a Windows driver or installable package.'
    selection='3g/Jamfile generic sources, required local includes, BeOS abstraction reference, LGPL license and firmware arrays.'
    license_note='Generic library files have LGPL-2.1-or-later notices. Firmware headers contain separate GPL-project distribution wording; preserve all notices.'
    files=@($records.ToArray() | Sort-Object path)
    unresolved_includes=@($missing.ToArray() | Sort-Object from,include -Unique)
}
$json = $manifest | ConvertTo-Json -Depth 7
[IO.File]::WriteAllText((Join-Path $root 'PROVENANCE.json'),$json,[Text.UTF8Encoding]::new($false))
[ordered]@{commit=$metadata.commit;files=$records.Count;bytes=($records | Measure-Object bytes -Sum).Sum;missing_includes=$manifest.unresolved_includes} | ConvertTo-Json -Depth 6

