param([string]$OutputDirectory = (Join-Path $PSScriptRoot '..\build\ui'))
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $out | Out-Null
$framework = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$compiler = Join-Path $framework 'csc.exe'
$wpf = Join-Path $framework 'WPF'
$references = @('WindowsBase.dll','PresentationCore.dll','PresentationFramework.dll') | ForEach-Object { '/reference:' + (Join-Path $wpf $_) }
$exe = Join-Path $out 'EchoConsole.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ /utf8output /reference:System.dll /reference:System.Core.dll /reference:System.Xaml.dll @references "/out:$exe" (Join-Path $root 'src\ui\EchoDevice.cs') (Join-Path $root 'src\ui\EchoConsole.cs')
if ($LASTEXITCODE -ne 0) { throw 'Echo Console compilation failed.' }
@'
<?xml version="1.0" encoding="utf-8"?>
<configuration><startup><supportedRuntime version="v4.0" sku=".NETFramework,Version=v4.8" /></startup>
<runtime><AppContextSwitchOverrides value="Switch.System.Windows.DoNotScaleForDpiChanges=false" /></runtime></configuration>
'@ | Set-Content -LiteralPath ($exe + '.config') -Encoding UTF8
$test = Start-Process -FilePath $exe -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput (Join-Path $out 'self-test.txt') -RedirectStandardError (Join-Path $out 'self-test-error.txt')
if ($test.ExitCode -ne 0) { throw 'Echo Console ABI self-test failed.' }
Get-Content -LiteralPath (Join-Path $out 'self-test.txt')
Write-Output "Built and self-tested: $exe"
