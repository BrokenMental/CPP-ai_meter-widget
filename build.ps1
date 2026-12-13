param([string]$OutDir='bin',[switch]$FormsOnly)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$fx = "$env:windir\Microsoft.NET\Framework64\v4.0.30319"
New-Item -ItemType Directory -Force $OutDir | Out-Null
$refs = @("/r:$fx\WPF\PresentationFramework.dll", "/r:$fx\WPF\PresentationCore.dll", "/r:$fx\WPF\WindowsBase.dll", '/r:System.Xaml.dll', '/r:System.Web.Extensions.dll', '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll')
& "$fx\csc.exe" /nologo /codepage:65001 /optimize+ "/out:$OutDir\Check.exe" @refs Usage.cs Check.cs
if ($LASTEXITCODE) { throw "Test build failed" }
& ".\$OutDir\Check.exe"
if ($LASTEXITCODE) { throw "Tests failed" }
& "$fx\csc.exe" /nologo /codepage:65001 /optimize+ /target:winexe /resource:Settings.xaml "/out:$OutDir\AiMeter.Forms.exe" @refs Usage.cs Widget.cs Settings.cs Worker.cs
if ($LASTEXITCODE) { throw "Widget build failed" }
if ($FormsOnly) {return}
$compiler = '.\bin\llvm-mingw-20261202-ucrt-x86_64\bin\clang++.exe'
if (!(Test-Path $compiler)) {throw 'Run .\setup-compiler.ps1 first'}
$flags = @('-std=c++17','-Os','-static','-s','-Wall','-Wextra','-Werror')
& $compiler @flags native/test.cpp -o "$OutDir\NativeTest.exe"
if ($LASTEXITCODE) {throw "Native test build failed"}
& ".\$OutDir\NativeTest.exe"
if ($LASTEXITCODE) {throw "Native tests failed"}
& $compiler @flags -municode -mwindows native/widget.cpp -o "$OutDir\AiMeter.exe" -lcomctl32 -lwtsapi32 -lgdi32 -lshell32 -luser32
if ($LASTEXITCODE) {throw "Native build failed"}
