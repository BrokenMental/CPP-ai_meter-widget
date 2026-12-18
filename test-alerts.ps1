# Windows PowerShell 5.1. Keep all installations and CLI profiles inside the build tree.
param([string]$OutDir='bin',[string]$Fixture,[int]$OwnerId,[long]$Window,[switch]$CodexCli)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path "$PSScriptRoot\$OutDir").Path
if(!$Fixture){$Fixture=(New-Item -ItemType Directory "$dir\build\alerts-$([guid]::NewGuid().ToString('N'))").FullName}
$Fixture=(Resolve-Path -LiteralPath $Fixture).Path
if(!$Fixture.StartsWith("$dir\build\",[StringComparison]::OrdinalIgnoreCase)){throw 'Expected an isolated fixture'}
$env:CODEX_HOME="$Fixture\.codex"
$env:CLAUDE_CONFIG_DIR=$Fixture
$env:COPILOT_HOME=$Fixture
$exe="$dir\AiMeterWidget.Forms.exe"
$a=[Reflection.Assembly]::LoadFile($exe)
$static=[Reflection.BindingFlags]'Static,NonPublic'
$instance=[Reflection.BindingFlags]'Instance,NonPublic'
$a.GetType('Meter').GetField('Home').SetValue($null,"$Fixture\local")
$launcher=$a.GetType('AiLauncher')
$launcher.GetField('Profile',$static).SetValue($null,$Fixture)
$helper=$a.GetType('AlertHelper')
$target=$helper.GetField('Target',$static)
$relay=$target.GetValue($null)
if($relay -ne "$Fixture\local\hooks\AiMeterWidget.Forms.exe"){throw 'Unsafe relay path'}
$paths=@(0..3 | ForEach-Object {$launcher.GetMethod('ConfigPath',$static).Invoke($null,@([int]$_))})
foreach($path in $paths){
    if(!$path.StartsWith("$Fixture\")){throw 'Non-fixture configuration'}
}
if($OwnerId){
    $arguments=[string[]]@('--settings',"$OwnerId","$Window",'--native','--connect-ai','Claude Code','GitHub Copilot','DeepSeek')
    $a.EntryPoint.Invoke($null,(,$arguments))
    return
}
$planType=$a.GetType('HookPlan')
function New-AlertPlan([int]$index,[bool]$remove=$false) {
    $provider=@('Codex','Claude Code','Antigravity','GitHub Copilot')[$index]
    [Activator]::CreateInstance($planType,$instance,$null,@($provider,$paths[$index],$remove),$null)
}
function Save-AlertPlan($plan) {$planType.GetMethod('Save',$instance).Invoke($plan,@($false))}
function Update-Relay {$helper.GetMethod('UpdateInstalled',$static).Invoke($null,$null)}
Update-Relay
if(Test-Path $relay){throw 'Installed before consent'}
[IO.File]::WriteAllText($paths[1],'{"other":1,"hooks":{"Stop":[{"hooks":[{"command":"other"}]}]}}')
$target.SetValue($null,"$Fixture\old folder's\AiMeterWidget.Forms.exe")
foreach($i in 0..3){Save-AlertPlan (New-AlertPlan $i)}
$duplicate=[IO.File]::ReadAllText($paths[0]) | ConvertFrom-Json
$duplicate.hooks.Stop+=@($duplicate.hooks.Stop[0])
[IO.File]::WriteAllText($paths[0],($duplicate | ConvertTo-Json -Depth 12 -Compress))
$target.SetValue($null,$relay)
foreach($i in 0..3){
    $plan=New-AlertPlan $i
    if(!$planType.GetField('Legacy',$instance).GetValue($plan)){throw "Migration missing for $i"}
    Save-AlertPlan $plan
    if($planType.GetProperty('Changed',$instance).GetValue((New-AlertPlan $i))){throw "Not idempotent for $i"}
}
$codex=([IO.File]::ReadAllText($paths[0]) | ConvertFrom-Json).hooks
if(@($codex.psobject.Properties).Count -ne 9 -or $codex.Stop.Count -ne 1 -or !$codex.Stop[0].hooks[0].command.Contains($relay)){throw 'Duplicate Codex hook'}
$helper.GetMethod('Install',$static).Invoke($null,@($true))
if((Get-FileHash $relay).Hash -ne (Get-FileHash $exe).Hash){throw 'Relay mismatch'}
if($CodexCli){
    $a.GetType('CodexLauncher').GetMethod('Trust',$static).Invoke($null,@($paths[0]))
    'Codex isolated app-server trust verified'
}
# Loading the same widget from a second directory must not change the hook commands.
$moved=Join-Path $Fixture 'moved'
[void](New-Item -ItemType Directory $moved)
Copy-Item -LiteralPath $exe -Destination $moved
$copy=[Reflection.Assembly]::LoadFile("$moved\AiMeterWidget.Forms.exe")
$copy.GetType('Meter').GetField('Home').SetValue($null,"$Fixture\local")
$check=[Activator]::CreateInstance($copy.GetType('HookPlan'),$instance,$null,@('Codex',$paths[0],$false),$null)
if($check.GetType().GetProperty('Changed',$instance).GetValue($check)){throw 'Move required reconnection'}
$removalType=$a.GetType('AiLauncher+Removal')
function New-Removal {[Activator]::CreateInstance($removalType,$true)}
$removal=New-Removal
[IO.File]::AppendAllText($paths[1],' ')
$blocked=$false
try {$removalType.GetMethod('Apply',$instance).Invoke($removal,$null)} catch {$blocked=$true}
if(!$blocked -or !(Test-Path $relay) -or !(Test-Path $paths[0])){throw 'Stale review applied'}
$lock=[IO.File]::Open($relay,'Open','Read','Read')
$blocked=$false
try {$removalType.GetMethod('Apply',$instance).Invoke((New-Removal),$null)} catch {$blocked=$true} finally {$lock.Dispose()}
if(!$blocked){throw 'Locked removal bypassed'}
foreach($i in 0..3){
    if($planType.GetProperty('Changed',$instance).GetValue((New-AlertPlan $i))){throw "Removal rollback failed for $i"}
}
$removalType.GetMethod('Apply',$instance).Invoke((New-Removal),$null)
$claude=[IO.File]::ReadAllText($paths[1]) | ConvertFrom-Json
if($claude.other -ne 1 -or $claude.hooks.Stop.Count -ne 1 -or $claude.hooks.Stop[0].hooks[0].command -ne 'other'){throw 'Unrelated settings lost'}
if((Test-Path $relay) -or (Test-Path $paths[3])){throw 'Uninstall failed'}
Update-Relay
if(Test-Path $relay){throw 'Reinstalled after removal'}
'Four providers migrated, deduplicated, preserved other settings, rejected stale review and uninstalled'
foreach($version in '1.0.0.0','99.0.0.0'){
    $src="$Fixture\fixture.cs"
    [IO.File]::WriteAllText($src,('using System.Reflection; [assembly: AssemblyProduct("AI Meter Widget")] [assembly: AssemblyVersion("'+$version+'")] class Test {static void Main(){}}'))
    & "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo "/out:$relay" $src
    if($LASTEXITCODE){throw 'Fixture compilation failed'}
    $original=(Get-FileHash $relay).Hash
    $lock=[IO.File]::Open($relay,'Open','Read','Read')
    try {Update-Relay} finally {$lock.Dispose()}
    if((Get-FileHash $relay).Hash -ne $original){throw 'Locked relay changed'}
    Update-Relay
    $expected=if($version.StartsWith('99')){$original}else{(Get-FileHash $exe).Hash}
    if((Get-FileHash $relay).Hash -ne $expected){throw "Update policy $version"}
}
'Locked update retained old file, retry updated, downgrade blocked'
