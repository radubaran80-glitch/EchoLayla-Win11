# Local pinned toolchain discovery only. No installation or PATH changes.
function Get-EchoToolchain {
    [CmdletBinding()]
    param([string]$ProjectRoot = (Join-Path $PSScriptRoot '..'))
    $root = [IO.Path]::GetFullPath($ProjectRoot)
    $vc = Join-Path $root 'toolchain\vc\VC\Tools\MSVC\14.44.35207'
    $sdk = Join-Path $root 'toolchain\sdk\c\Include\10.0.26100.0'
    $wdk = Join-Path $root 'toolchain\wdk\c\Include\10.0.26100.0'
    $kernelLib = Join-Path $root 'toolchain\wdk\c\Lib\10.0.26100.0\km\x64'
    $result = [pscustomobject]@{
        Root = $root
        Compiler = Join-Path $vc 'bin\Hostx64\x64\cl.exe'
        Linker = Join-Path $vc 'bin\Hostx64\x64\link.exe'
        Dumpbin = Join-Path $vc 'bin\Hostx64\x64\dumpbin.exe'
        CompilerVersion = '14.44.35207'
        KitPackageVersion = '10.0.26100.6584'
        KitHeaderVersion = '10.0.26100.0'
        KernelLibraryDirectory = $kernelLib
        IncludeDirectories = @((Join-Path $vc 'include'), (Join-Path $sdk 'ucrt'),
            (Join-Path $sdk 'shared'), (Join-Path $wdk 'km'), (Join-Path $wdk 'km\crt'))
        KernelLibraries = @('ntoskrnl.lib', 'hal.lib', 'portcls.lib', 'ks.lib',
            'ksguid.lib', 'wmilib.lib', 'bufferoverflowfastfailk.lib')
    }
    $required = @($result.Compiler, $result.Linker, $result.Dumpbin) + $result.IncludeDirectories
    $required += @($result.KernelLibraries | ForEach-Object { Join-Path $kernelLib $_ })
    foreach ($path in $required) {
        if (!(Test-Path -LiteralPath $path)) {
            throw "Pinned toolchain file/directory missing: $path. Run the existing Acquire-Toolchain.ps1 first."
        }
    }
    return $result
}
