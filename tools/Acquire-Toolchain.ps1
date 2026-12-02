[CmdletBinding()]
param([ValidateSet('vc','kits')][string]$Part)
$ErrorActionPreference='Stop'
$root=Join-Path $PSScriptRoot '..\toolchain'
$root=[IO.Path]::GetFullPath($root)
$archive=Join-Path $root 'downloads'
New-Item -ItemType Directory -Path $archive -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-Archive([string]$Url,[string]$Path,[string]$Hash) {
    if(-not (Test-Path -LiteralPath $Path)) {
        Write-Output ('Downloading '+[IO.Path]::GetFileName($Path))
        Invoke-WebRequest -Uri $Url -OutFile ($Path+'.partial') -TimeoutSec 300
        Move-Item -LiteralPath ($Path+'.partial') -Destination $Path
    }
    $actual=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if($Hash -and $actual -ne $Hash){throw ('SHA256 mismatch: '+$Path)}
    return $actual
}
if($Part -eq 'vc') {
    $packages=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'manifests\msvc-14.44.json') -Raw | ConvertFrom-Json
    foreach($package in $packages) {
        foreach($payload in $package.payloads) {
            $file=Join-Path $archive $payload.fileName
            Get-Archive $payload.url $file $payload.sha256 | Write-Output
            $out=Join-Path $root ('vc-packages\'+$package.id)
            if(-not (Test-Path -LiteralPath $out)) {
                [IO.Compression.ZipFile]::ExtractToDirectory($file,$out)
            }
            $contents=Join-Path $out 'Contents'
            if(Test-Path -LiteralPath $contents) {
                New-Item -ItemType Directory -Path (Join-Path $root 'vc') -Force | Out-Null
                Get-ChildItem -LiteralPath $contents | ForEach-Object {
                    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $root 'vc') -Recurse -Force
                }
            }
        }
    }
} else {
    $version='10.0.26100.6584'
    $map=[ordered]@{
        'microsoft.windows.wdk.x64'='wdk'
        'microsoft.windows.sdk.cpp'='sdk'
        'microsoft.windows.sdk.cpp.x64'='sdk-x64'
    }
    $manifest=@()
    $pins=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'manifests\windows-kits.json') -Raw | ConvertFrom-Json
    foreach($id in $map.Keys) {
        $name=$id+'.'+$version+'.nupkg'
        $url='https://api.nuget.org/v3-flatcontainer/'+$id+'/'+$version+'/'+$name
        $file=Join-Path $archive $name
        $pin=@($pins | Where-Object { $_.id -eq $id -and $_.version -eq $version })
        if($pin.Count -ne 1){throw ('Missing pinned checksum: '+$id)}
        $digest=@(Get-Archive $url $file $pin[0].sha256)[-1]
        $out=Join-Path $root $map[$id]
        if(-not (Test-Path -LiteralPath $out)) {
            [IO.Compression.ZipFile]::ExtractToDirectory($file,$out)
        }
        $manifest+=@{id=$id;version=$version;url=$url;sha256=$digest;directory=$out}
        Write-Output ('Ready '+$id)
    }
    $manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'kits-manifest.json') -Encoding utf8
}
