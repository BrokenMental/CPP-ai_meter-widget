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
    $arguments=[string[]]@('--settings',"$OwnerId","$Window",'--native','--connect-ai','helperError=2','Claude Code','GitHub Copilot','DeepSeek')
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
if((Update-Relay).ToString() -ne 'None' -or (Test-Path $relay)){throw 'Installed before consent'}
# A pre-2.1.78 npm CLI rejects the entire configuration when StopFailure is present.
$savedPath=$env:PATH
$env:PATH=$Fixture+';'+$savedPath
[IO.File]::WriteAllText("$Fixture\claude.cmd",'@exit /b 1')
$package=New-Item -ItemType Directory "$Fixture\node_modules\@anthropic-ai\claude-code"
$manifest=Join-Path $package.FullName 'package.json'
function Set-ClaudeVersion([string]$version) {
    [IO.File]::WriteAllText($manifest,(@{version=$version} | ConvertTo-Json -Compress))
}
Set-ClaudeVersion '2.0.35'
$oldCommand=$planType.GetMethod('Command',$static).Invoke($null,@($relay,'--claude-hook'))
$entry=@{type='command';shell='powershell';command=$oldCommand;timeout=4}
$group=@{hooks=@($entry)}
$before=@{hooks=@{Stop=@($group,$group);StopFailure=@($group)}}
[IO.File]::WriteAllText($paths[1],($before | ConvertTo-Json -Depth 10))
$migration=New-AlertPlan 1
if(!$planType.GetField('Legacy',$instance).GetValue($migration)){throw 'Missed same-path Claude upgrade'}
Save-AlertPlan $migration
$events=([IO.File]::ReadAllText($paths[1]) | ConvertFrom-Json).hooks
if($events.StopFailure -or @($events.psobject.Properties).Count -ne 3){throw 'Unexpected legacy Claude events'}
foreach($event in 'UserPromptSubmit','Stop','SessionEnd'){
    $cmd=$events.$event[0].hooks[0].command
    if($events.$event.Count -ne 1 -or $cmd -cnotmatch '^powershell\.exe -NoProfile -NonInteractive -EncodedCommand (\S+)$' -or
       [Text.Encoding]::Unicode.GetString([Convert]::FromBase64String($Matches[1])) -cne $oldCommand){throw "Claude command: $event"}
}
Set-ClaudeVersion '2.1.77'
if($planType.GetProperty('Changed',$instance).GetValue((New-AlertPlan 1))){throw 'Early StopFailure'}
Set-ClaudeVersion '2.1.78'
Save-AlertPlan (New-AlertPlan 1)
$current=[IO.File]::ReadAllText($paths[1]) | ConvertFrom-Json
if(!$current.hooks.StopFailure){throw 'Missing StopFailure'}
$current.hooks.Stop[0].hooks[0].timeout=9
[IO.File]::WriteAllText($paths[1],($current | ConvertTo-Json -Depth 10))
$blocked=$false
try {New-AlertPlan 1 | Out-Null} catch {$blocked=$true}
if(!$blocked){throw 'Edited Claude hook overwritten'}
$env:PATH=$savedPath
'Claude same-path migration, command encoding, version boundary and edited hook protection passed'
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
[void]$helper.GetMethod('Install',$static).Invoke($null,@($true))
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
if((Update-Relay).ToString() -ne 'None' -or (Test-Path $relay)){throw 'Reinstalled after removal'}
'Four providers migrated, deduplicated, preserved other settings, rejected stale review and uninstalled'
$requestType=$a.GetType('AiLauncher+Request')
function Invoke-FailingRequest([string]$provider) {
    $request=[Activator]::CreateInstance($requestType,$instance,$null,@($provider),$null)
    $run=$requestType.GetMethod('Run',$instance)
    [void]$run.Invoke($request,@($false))
    if(!$requestType.GetField('Details',$instance).GetValue($request)){throw 'Review failed'}
    [void]$run.Invoke($request,@($true))
    $failure=$requestType.GetField('Error',$instance).GetValue($request)
    if(!$failure){throw 'Expected connection failure'}
    return $failure
}
$env:PATH=$Fixture+';'+$env:PATH
[IO.File]::WriteAllText("$Fixture\claude.cmd",'@exit /b 1')
function Test-LockedProfile {
    $lock=[IO.File]::Open($paths[1],'Open','Read','Read')
    try {$failure=Invoke-FailingRequest 'Claude Code'} finally {$lock.Dispose()}
    if($failure -notmatch '잠금|사용 중'){throw "Missing remedy: $failure"}
}
[IO.File]::WriteAllText($relay,'not a relay')
$failure=Invoke-FailingRequest 'Claude Code'
if($failure -notlike '*도우미 설치 실패*파일*' -or [IO.File]::ReadAllText($relay) -ne 'not a relay'){throw "Conflict: $failure"}
if((Update-Relay).ToString() -ne 'Invalid'){throw 'Missing invalid file warning'}
Move-Item -LiteralPath $relay -Destination "$Fixture\conflict.txt"
Test-LockedProfile
if(Test-Path $relay){throw 'Unused new copy survived a failed settings write'}
# Simulate a Codex app-server that exits before answering hooks/list.
[IO.File]::WriteAllText("$Fixture\empty.cs",'class Empty { static void Main() {} }')
& "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo "/out:$Fixture\codex.exe" "$Fixture\empty.cs"
if($LASTEXITCODE){throw 'Mock CLI compilation failed'}
$before=(Get-FileHash $paths[0]).Hash
$failure=Invoke-FailingRequest 'Codex'
if((Test-Path $relay) -or (Get-FileHash $paths[0]).Hash -ne $before){throw 'Trust rollback or new copy cleanup failed'}
[IO.File]::WriteAllText($paths[2],'{')
Test-LockedProfile
if(!(Test-Path $relay)){throw 'Removed copy with unreadable settings'}
[IO.File]::WriteAllText($paths[2],'{}')
Move-Item -LiteralPath $relay -Destination "$Fixture\retained.exe"
Save-AlertPlan (New-AlertPlan 3)
Test-LockedProfile
if(!(Test-Path $relay)){throw 'Removed shared relay'}
Save-AlertPlan (New-AlertPlan 3 $true)
Test-LockedProfile
if(!(Test-Path $relay)){throw 'Removed pre-existing relay'}
'Failed config and trust cleanup passed, shared and pre-existing copies retained'
foreach($version in '1.0.0.0','99.0.0.0'){
    $src="$Fixture\fixture.cs"
    [IO.File]::WriteAllText($src,('using System.Reflection; [assembly: AssemblyProduct("AI Meter Widget")] [assembly: AssemblyVersion("'+$version+'")] class Test {static void Main(){}}'))
    & "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo "/out:$relay" $src
    if($LASTEXITCODE){throw 'Fixture compilation failed'}
    $original=(Get-FileHash $relay).Hash
    $lock=[IO.File]::Open($relay,'Open','Read','Read')
    try {$issue=Update-Relay} finally {$lock.Dispose()}
    if($version.StartsWith('1.') -and "$issue" -notin 'Locked','Denied'){throw "Missing lock diagnosis: $issue"}
    if((Get-FileHash $relay).Hash -ne $original){throw 'Locked relay changed'}
    if((Update-Relay).ToString() -ne 'None'){throw 'Failed to clear update warning'}
    $expected=if($version.StartsWith('99')){$original}else{(Get-FileHash $exe).Hash}
    if((Get-FileHash $relay).Hash -ne $expected){throw "Update policy $version"}
}
'Locked update retained old file, retry updated, downgrade blocked'
