$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$compiler='bin\llvm-mingw-20261202-ucrt-x86_64\bin'
if ((Test-Path "$compiler\clang++.exe") -and (Test-Path "$compiler\x86_64-w64-mingw32-windres.exe")) {return}
$archive='llvm-mingw-20261202-ucrt-x86_64.zip'
$sha='89853ceeae5863c9e69b13576d0da910b586aff5b250a3a4c2951cd71b497158'
New-Item -ItemType Directory -Force bin | Out-Null
$zip=Join-Path "$PWD\bin" $archive
if (!(Test-Path $zip)) {
    Invoke-WebRequest -Uri "https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/$archive" -OutFile $zip
}
if((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $sha){throw 'Unexpected compiler archive SHA256'}
tar.exe -xf $zip -C bin
if($LASTEXITCODE){throw 'Compiler extraction failed'}
