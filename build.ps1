param([string]$OutDir='bin',[switch]$FormsOnly,[switch]$Package)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
if ($Package) {throw 'Unsigned builds cannot be packaged. Build, sign, then run .\package-release.ps1.'}
$fx = "$env:windir\Microsoft.NET\Framework64\v4.0.30319"
$buildDir=Join-Path $OutDir 'build'
New-Item -ItemType Directory -Force $buildDir | Out-Null
$refs = @("/r:$fx\WPF\PresentationFramework.dll", "/r:$fx\WPF\PresentationCore.dll", "/r:$fx\WPF\WindowsBase.dll", '/r:System.Xaml.dll', '/r:System.Web.Extensions.dll', '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll')
& "$fx\csc.exe" /nologo /codepage:65001 /optimize+ "/out:$buildDir\Check.exe" @refs Usage.cs Check.cs
if ($LASTEXITCODE) { throw "Test build failed" }
& "$buildDir\Check.exe"
if ($LASTEXITCODE) { throw "Tests failed" }
& "$fx\csc.exe" /nologo /codepage:65001 /optimize+ /target:winexe /win32icon:assets/AiMeterWidget.ico /resource:Settings.xaml "/out:$OutDir\AiMeterWidget.Forms.exe" @refs "/r:$fx\WPF\UIAutomationClient.dll" "/r:$fx\WPF\UIAutomationTypes.dll" Usage.cs Widget.cs Settings.cs Worker.cs TerminalTab.cs CodexLauncher.cs AlertHelper.cs HookPlan.cs
if ($LASTEXITCODE) { throw "Widget build failed" }
if ($FormsOnly) {return}
$compiler = '.\bin\llvm-mingw-20261202-ucrt-x86_64\bin\clang++.exe'
if (!(Test-Path $compiler)) {throw 'Run .\setup-compiler.ps1 first'}
$flags = @('-std=c++17','-Os','-static','-s','-Wall','-Wextra','-Werror')
& $compiler @flags native/test.cpp -o "$buildDir\NativeTest.exe"
if ($LASTEXITCODE) {throw "Native test build failed"}
& "$buildDir\NativeTest.exe"
if ($LASTEXITCODE) {throw "Native tests failed"}
$windres=Join-Path (Split-Path $compiler) 'x86_64-w64-mingw32-windres.exe'
& $windres -i native/widget.rc -O coff -o "$buildDir\widget.res.o"
if ($LASTEXITCODE) {throw "Icon resource build failed"}
$libs = @('-lcomctl32','-lwtsapi32','-lgdi32','-lshell32','-luser32','-lwinmm','-lole32','-luuid')
& $compiler @flags -DUNICODE native/widget_test.cpp "$buildDir\widget.res.o" -o "$buildDir\WidgetTest.exe" @libs
if ($LASTEXITCODE) {throw "Widget test build failed"}
& "$buildDir\WidgetTest.exe"
if ($LASTEXITCODE) {throw "Widget tests failed"}
& $compiler @flags -municode -mwindows native/widget.cpp "$buildDir\widget.res.o" -o "$OutDir\AiMeterWidget.exe" @libs
if ($LASTEXITCODE) {throw "Native build failed"}
Copy-Item -LiteralPath "$PSScriptRoot\codex-terminal.ps1" -Destination $OutDir -Force
Copy-Item -LiteralPath "$PSScriptRoot\claude-status.ps1" -Destination $OutDir -Force
