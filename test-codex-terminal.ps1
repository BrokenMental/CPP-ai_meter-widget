# Run in a fresh powershell.exe or pwsh.exe with -NoProfile. No live CLI or account.
param([string]$OutDir='bin')
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot "$OutDir\build\shell-$([guid]::NewGuid().ToString('N'))")).FullName
Copy-Item -LiteralPath "$PSScriptRoot\codex-terminal.ps1" -Destination $dir
@'
class Mock {
    static void Main(string[] args) {
        if(args.Length==1 && args[0]=="--tab-id")
            System.Console.WriteLine("u0123456789abcdef0123456789abcdef");
    }
}
'@ | Set-Content "$dir\mock.cs" -Encoding Ascii
& "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe "/out:$dir\AiMeterWidget.Forms.exe" "$dir\mock.cs"
if($LASTEXITCODE){throw 'Mock helper build failed'}
@'
"$env:AIMETER_TAB|$($args -join '|')$(if($MyInvocation.ExpectingInput){'|'+($input -join '|')})"
'@ | Set-Content "$dir\codex.ps1" -Encoding Ascii
foreach ($name in 'agy','claude','copilot') {Copy-Item "$dir\codex.ps1" "$dir\$name.ps1"}
$env:PATH=$dir
$env:WT_SESSION=[guid]::NewGuid().ToString()
$env:AIMETER_TAB='original'
. "$dir\codex-terminal.ps1"
if((Get-Command codex).CommandType -ne 'Function'){throw 'Missing profile function'}
$key='u0123456789abcdef0123456789abcdef'
if((codex) -cne "$key|--no-daemon"){throw 'Plain launch'}
if((codex resume 'two words') -cne "$key|--no-daemon|resume|two words"){throw 'Resume'}
if((codex exec foo) -cne 'original|exec|foo'){throw 'Exec'}
if((codex --version) -cne 'original|--version'){throw 'Version'}
if(('pipe' | codex) -cne 'original||pipe'){throw 'Pipeline'}
foreach ($name in 'agy','claude','copilot') {
    if ((& $name) -cne "$key|") {throw "$name launch"}
    if ((& $name --resume 'two words') -cne "$key|--resume|two words") {throw "$name resume"}
    if ((& $name --version) -cne 'original|--version') {throw "$name version"}
    if (('pipe' | & $name) -cne 'original||pipe') {throw "$name pipeline"}
}
function global:agy { 'existing' }
Set-Alias -Name claude -Value Get-Date
. "$dir\codex-terminal.ps1"
if ((agy) -ne 'existing' -or (Get-Alias claude).Definition -ne 'Get-Date') {throw 'Shell override'}
if($env:AIMETER_TAB -ne 'original'){throw 'Leaked tab'}
"PowerShell $($PSVersionTable.PSVersion) passed"
