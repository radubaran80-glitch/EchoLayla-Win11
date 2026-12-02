# SPDX-License-Identifier: LGPL-2.1-or-later
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$vc = Join-Path $root 'toolchain\vc\VC\Tools\MSVC\14.44.35207'
$sdkInclude = Join-Path $root 'toolchain\sdk\c\Include\10.0.26100.0'
$wdkInclude = Join-Path $root 'toolchain\wdk\c\Include\10.0.26100.0'
$sdkLib = Join-Path $root 'toolchain\sdk-x64\c'
$compiler = Join-Path $vc 'bin\Hostx64\x64\cl.exe'
$generated = Join-Path $PSScriptRoot 'generated\generic'
$objects = Join-Path $PSScriptRoot 'objects'
[IO.Directory]::CreateDirectory($objects) | Out-Null
& (Join-Path $root 'src\hardware\Patch-Generic.ps1') -DestinationDirectory $generated
$includes = @("/I$vc\include", "/I$sdkInclude\ucrt", "/I$sdkInclude\shared",
    "/I$wdkInclude\km", "/I$wdkInclude\km\crt", "/I$root\src\hardware",
    "/external:I$generated", '/external:W0', "/I$generated\DSP", "/I$generated\ASIC")
$kernel = @('/nologo', '/c', '/std:c++17', '/kernel', '/GR-', '/EHs-c-',
    '/Zc:throwingNew-', '/D_AMD64_', '/DAMD64', '/D_WIN64',
    '/D_WIN32_WINNT=0x0A00', '/DNTDDI_VERSION=0x0A00000C',
    '/DECHO_WDM', '/DECHO3G_FAMILY', '/DAUTO_DUCK_ALLOCATE', "/Fo$objects\")
& $compiler @kernel @includes /W4 /WX (Join-Path $root 'src\hardware\OsSupportWDM.cpp') (Join-Path $PSScriptRoot 'WdkIntegrationCompile.cpp')
if ($LASTEXITCODE -ne 0) { throw 'WDM adapter or PortCls/Echo ABI compile failed.' }
$sources = @(Get-ChildItem -LiteralPath $generated -Filter '*.cpp' | Where-Object Name -ne 'OsSupportBeOS.cpp' | ForEach-Object FullName)
& $compiler @kernel @includes /W3 /WX /D_CRT_SECURE_NO_WARNINGS @sources 2>&1 |
    Tee-Object -FilePath (Join-Path $PSScriptRoot 'generic-compile.log')
if ($LASTEXITCODE -ne 0) { throw 'Generic hardware-core WDK compile failed.' }
$test = Join-Path $PSScriptRoot 'DmaAddressChecksTests.exe'
& $compiler /nologo /std:c++17 /EHsc /MT /W4 /WX "/I$vc\include" "/I$sdkInclude\ucrt" "/Fo$objects\DmaAddressChecksTests.obj" "/Fe$test" (Join-Path $PSScriptRoot 'DmaAddressChecksTests.cpp') /link /NODEFAULTLIB:OLDNAMES.lib "/LIBPATH:$vc\lib\x64" "/LIBPATH:$sdkLib\ucrt\x64" "/LIBPATH:$sdkLib\um\x64"
if ($LASTEXITCODE -ne 0) { throw 'Host arithmetic test compile failed.' }
& $test
if ($LASTEXITCODE -ne 0) { throw 'DMA arithmetic boundary test failed.' }
Write-Output "PASS: WDK adapter + PortCls/Echo ABI + $($sources.Count) generic translation units + DMA arithmetic boundaries. No driver was loaded and no hardware was tested."
