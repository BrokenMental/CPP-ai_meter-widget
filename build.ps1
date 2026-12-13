$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$fx = "$env:windir\Microsoft.NET\Framework64\v4.0.30319"
New-Item -ItemType Directory -Force bin | Out-Null
$refs = @("/r:$fx\WPF\PresentationFramework.dll", "/r:$fx\WPF\PresentationCore.dll", "/r:$fx\WPF\WindowsBase.dll", '/r:System.Xaml.dll', '/r:System.Web.Extensions.dll', '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll')
& "$fx\csc.exe" /nologo /codepage:65001 /optimize+ /out:bin\Check.exe @refs Usage.cs Check.cs
if ($LASTEXITCODE) { throw "Test build failed" }
& .\bin\Check.exe
if ($LASTEXITCODE) { throw "Tests failed" }
if (Test-Path Widget.cs) {
    & "$fx\csc.exe" /nologo /codepage:65001 /optimize+ /target:winexe /resource:Settings.xaml /out:bin\AiMeter.exe @refs Usage.cs Widget.cs
    if ($LASTEXITCODE) { throw "Widget build failed" }
}
