# Windows PowerShell 5.1, STA. Writes only to bin and uses synthetic readings.
param([string]$OutDir='bin',[switch]$HooksOnly)
$ErrorActionPreference='Stop'
$previewDir=(New-Item -ItemType Directory -Force "$PSScriptRoot\$OutDir\build\previews").FullName
Add-Type -AssemblyName System.Windows.Forms,UIAutomationClient
[Windows.Forms.Application]::EnableVisualStyles()
$assembly=[Reflection.Assembly]::LoadFile("$PSScriptRoot\$OutDir\AiMeterWidget.Forms.exe")
$planType=$assembly.GetType('HookPlan')
$planFlags=[Reflection.BindingFlags]'Instance,NonPublic'
function New-HookPlan([string]$provider,[string]$file,[bool]$remove=$false) {
    [Activator]::CreateInstance($planType,$planFlags,$null,@($provider,$file,$remove),$null)
}
foreach($provider in 'Claude Code','Antigravity','GitHub Copilot'){
    $file=[IO.Path]::Combine($previewDir,[guid]::NewGuid().ToString('N')+'.json')
    if($provider -eq 'Claude Code'){[IO.File]::WriteAllText($file,'{"theme":"dark","hooks":{"Stop":[{"hooks":[{"type":"command","command":"example"}]}]}}')}
    if($provider -eq 'Antigravity'){[IO.File]::WriteAllText($file,'{"existing":{"enabled":false}}')}
    $plan=New-HookPlan $provider $file
    if(!$planType.GetProperty('Changed',$planFlags).GetValue($plan)){throw 'Missing review'}
    $planType.GetMethod('Save',$planFlags).Invoke($plan,@($false))
    if($planType.GetProperty('Changed',$planFlags).GetValue((New-HookPlan $provider $file))){throw 'Unexpected repeated approval'}
    $saved=Get-Content -Raw -Encoding UTF8 -LiteralPath $file | ConvertFrom-Json
    if($provider -eq 'Claude Code' -and ($saved.theme -ne 'dark' -or $saved.hooks.Stop.Count -ne 2 -or
        $saved.hooks.Stop[0].hooks[0].command -ne 'example')){throw 'Existing Claude settings changed'}
    if($provider -eq 'Antigravity' -and (!$saved.existing -or !$saved.'ai-meter-widget'.Stop)){throw 'Missing Antigravity hook'}
    if($provider -eq 'GitHub Copilot'){
        $events=@{userPromptSubmitted='start';agentStop='stop';sessionEnd='end'}
        foreach($event in $events.Keys){
            $entries=$saved.hooks.$event
            if($entries.Count -ne 1 -or !$entries[0].exec -or $entries[0].args.Count -ne 1 -or
               $entries[0].args[0] -cne "--copilot-$($events[$event])"){throw "Copilot hook mismatch: $event"}
        }
    }
}
$terminalState=$assembly.GetType('Worker').GetMethod('TerminalStatusLine',[Reflection.BindingFlags]'Static,NonPublic')
function Convert-TerminalHook([string]$mode,$fields) {
 $fields.cwd='C:\Parent\Project'
 $json=[string]($fields | ConvertTo-Json -Compress)
 $terminalState.Invoke($null,@($mode,$json,[long]100))
}
$claude=@{hook_event_name='Stop';session_id='same';last_assistant_message='synthetic'}
$agy=@{hookEventName='Stop';conversationId='same';fullyIdle=$true;terminationReason='NO_TOOL_CALL'}
$copilot=@{sessionId='same';transcriptPath='synthetic'}
if((Convert-TerminalHook '--claude-hook' $claude) -cne "done`tClaude:same`t`tProject`t100"){throw 'Claude completion'}
if((Convert-TerminalHook '--agy-hook' $agy) -cne "done`tAntigravity:same`t`tProject`t100"){throw 'Antigravity completion'}
foreach($mode in 'start','stop','end'){
    $state=@{start='submit';stop='done';end='end'}[$mode]
    if((Convert-TerminalHook "--copilot-$mode" $copilot) -cne "$state`tCopilot:same`t`tProject`t100"){throw "Copilot status: $mode"}
}
$agy.fullyIdle=$false
if($null -ne (Convert-TerminalHook '--agy-hook' $agy)){throw 'Antigravity background activity'}
$agy.fullyIdle=$true
$agy.rootConversationId='parent'
if($null -ne (Convert-TerminalHook '--agy-hook' $agy)){throw 'Antigravity subagent'}
$projectState=$assembly.GetType('Worker').GetMethod('CodexStatusLine',[Reflection.BindingFlags]'Static,NonPublic')
$hookInput=@{hook_event_name='Stop';session_id='session-a';turn_id='turn-a';cwd='C:\Parent\Project';last_assistant_message='synthetic answer';prompt='synthetic prompt'}
function Convert-HookInput($inputFields,[long]$stamp) {
 $json=[string]($inputFields | ConvertTo-Json -Compress)
 $projectState.Invoke($null,@($json,$stamp))
}
$line=Convert-HookInput $hookInput 123
if($line -cne "done`tsession-a`tturn-a`tProject`t123"){throw 'Codex hook forwards unexpected fields'}
$hookInput['agent_id']='subagent'
if($null -ne (Convert-HookInput $hookInput 124)){throw 'subagent changed parent status'}
$hookInput.Remove('agent_id')
$hookInput['tool_name']='request_user_input'
$hookInput['hook_event_name']='PreToolUse'
if((Convert-HookInput $hookInput 125) -cne "input`tsession-a`tturn-a`tProject`t125"){throw 'Codex input request'}
$hookInput['hook_event_name']='PostToolUse'
if((Convert-HookInput $hookInput 126) -cne "work`tsession-a`tturn-a`tProject`t126"){throw 'Codex input resolution'}
$hookInput['tool_name']='Bash'
if($null -ne (Convert-HookInput $hookInput 127)){throw 'Unrelated tool changed input state'}
$hookInput['hook_event_name']='PostModelRequest'
$hookInput['status']='failed'
$hookInput['error']='synthetic error details'
if((Convert-HookInput $hookInput 125) -cne "error`tsession-a`tturn-a`tProject`t125"){throw 'Codex error hook projection'}
# Keep all review evidence synthetic and isolated from the user's Codex home.
$oldCodexHome=$env:CODEX_HOME
try {
    $env:CODEX_HOME=Join-Path $previewDir ([guid]::NewGuid().ToString('N'))
    $request=[datetime]::new(2026,12,29,0,0,1,[DateTimeKind]::Local)
    $stamp=$request.ToFileTimeUtc()
    $dir=New-Item -ItemType Directory -Force "$env:CODEX_HOME\sessions\2026\12\28"
    $rollout=Join-Path $dir.FullName 'rollout-review.jsonl'
    $permission=@{session_id='session-a';turn_id='turn-a';hook_event_name='PermissionRequest';tool_name='Bash'}
    $meta=@{type='session_meta';payload=@{session_id='session-a';parent_thread_id='session-a'
        source=@{subagent=@{other='guardian'}}}} | ConvertTo-Json -Depth 5 -Compress
    $review=@{type='event_msg';timestamp=$request.ToUniversalTime().ToString('o');payload=@{
        type='task_started';root_turn_id='turn-a';turn_attribution=@{turn_trigger='guardian_review';parent_turn_id='turn-a'}
    }} | ConvertTo-Json -Depth 4 -Compress
    $manual="approval`tsession-a`tturn-a`tCodex`t$stamp"
    function Assert-ManualApproval([string]$reason) {
        if((Convert-HookInput $permission $stamp) -cne $manual){throw "Missing approval for $reason"}
    }
    Assert-ManualApproval 'missing review'
    $record="$meta`n$review`n"
    foreach($invalid in @(
        $record.Replace('session-a','session-b'),
        $record.Replace('turn-a','turn-b'),
        $record.Replace('"guardian"','"worker"'),
        $record.Replace('guardian_review','user'),
        $record.Replace('event_msg','response_item'),
        "$meta`n{`"type`":`"task_started`"",
        ($record+'{"type":"event_msg","payload":{"type":"task_complete"}}'),
        ($record+'{"type":"event_msg","payload":{"type":"turn_aborted"}}'),
        ($record+$review.Replace('turn-a','turn-b'))
    )){
        [IO.File]::WriteAllText($rollout,$invalid)
        Assert-ManualApproval 'unrelated, damaged or ended review'
    }
    # Real metadata can exceed the prefix buffer. Ignore long unrelated records
    # and incomplete writes after the newest review start.
    $padded=$meta.Substring(0,$meta.Length-1)+',"padding":"'+('x'*20000)+'"}'
    $message=@{type='response_item';text=('x'*40000)} | ConvertTo-Json -Compress
    [IO.File]::WriteAllText($rollout,"$padded`n$review`n$message`n{")
    foreach($offset in -3,3) {
        if(!(Convert-HookInput $permission ($request.AddSeconds($offset).ToFileTimeUtc()))){throw 'Unrelated review time'}
    }
    $permission.tool_name='mcp__fixture__action'
    Assert-ManualApproval 'other tool'
    foreach($tool in 'Bash','apply_patch'){
        $permission.tool_name=$tool
        if($null -ne (Convert-HookInput $permission $stamp)){throw "Automatic review alerted for $tool"}
    }
    $permission.hook_event_name='PreToolUse'
    $permission.tool_name='request_user_input'
    if((Convert-HookInput $permission $stamp) -cne "input`tsession-a`tturn-a`tCodex`t$stamp"){throw 'Review hid user input'}
    'Codex automatic review and manual approval fallback passed'
} finally {$env:CODEX_HOME=$oldCodexHome}
if($HooksOnly){'Hook registration and event parsing passed';return}
$type=$assembly.GetType('Widget')
$w=[Activator]::CreateInstance($type,$true)
$flags=[Reflection.BindingFlags]'Instance,NonPublic'
function Read-Field($name) { $type.GetField($name,$flags).GetValue($w) }
function Invoke-Widget($name) {$type.GetMethod($name,$flags).Invoke($w,$null)}
function Pump-Messages($milliseconds) {
 $timer=[Diagnostics.Stopwatch]::StartNew()
 while($timer.ElapsedMilliseconds -lt $milliseconds){[Windows.Forms.Application]::DoEvents();Start-Sleep -Milliseconds 15}
}
function Save-Window($name) {
 $img=[Drawing.Bitmap]::new($w.Width,$w.Height)
 $w.DrawToBitmap($img,$w.ClientRectangle)
 $img.Save("$previewDir\$name.png",[Drawing.Imaging.ImageFormat]::Png)
 $img.Dispose()
}
$type.GetField('config',$flags).SetValue($w,"$previewDir\preview-settings.txt")
$type.GetField('configReadOnly',$flags).SetValue($w,$false)
[void](Invoke-Widget LoadOptions)
$states=Read-Field states
try {
 $states.Clear()
 $type.GetField('mini',$flags).SetValue($w,$false)
 $type.GetField('used',$flags).SetValue($w,$false)
 $type.GetField('weight',$flags).SetValue($w,[double]0)
 $w.Opacity=1
 foreach($key in 'Codex','Antigravity'){
    $st=[Activator]::CreateInstance($type.GetNestedType('State',[Reflection.BindingFlags]::NonPublic),$true)
    $st.Queried=$st.Updated=[DateTime]::Now
    $json='{"meters":[{"service":"","label":"주간","remaining":93}]}'
    if($key -eq 'Antigravity'){$json='{"meters":[{"service":"Gemini Models","label":"5시간","remaining":100},{"service":"Gemini Models","label":"주간","remaining":0.44},{"service":"Claude and GPT models","label":"5시간","remaining":100},{"service":"Claude and GPT models","label":"주간","remaining":100}]}'}
    $st.Rows=$assembly.GetType('Meter').GetMethod('Decode').Invoke($null,@('Custom',$json))
    $st.Rows[0].Reset=[DateTimeOffset]::Now.AddHours(4.8)
    $states[$key]=$st
 }
 Invoke-Widget LayoutWidget
 $w.Show()
 Pump-Messages 300
 $hint=(Read-Field hints).GetToolTip((Read-Field slider))
 if(!$hint.EndsWith(([string](Read-Field transparency)+'%'))){throw 'Transparency tooltip'}
 Save-Window 'full'
 (Read-Field metric).PerformClick()
 Pump-Messages 650
 if(!(Read-Field used) -or (Read-Field weight) -ne 1){throw 'percentage transition'}
 (Read-Field mode).PerformClick()
 Pump-Messages 300
 Save-Window 'mini'
 if(!(Read-Field mini)){throw 'mini mode'}
 $w.Hide()
 if((Read-Field poll).Enabled -or (Read-Field clock).Enabled){throw 'hidden timers'}
 $w.Show()
 Pump-Messages 300
 if(!(Read-Field poll).Enabled -or $st.Busy){throw 'restore'}
 Invoke-Widget OpenSettings
 Pump-Messages 2000
 $child=Read-Field settings
 if(!$child -or $child.HasExited){throw 'child'}
 $root=[System.Windows.Automation.AutomationElement]::RootElement
 $window=$root.FindFirst([System.Windows.Automation.TreeScope]::Children,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$child.Id))
 if(!$window){
 $parent=[System.Windows.Automation.AutomationElement]::FromHandle($w.Handle)
 $window=$parent.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$child.Id))
 }
 if(!$window){$child.Refresh();$child | Select-Object Id,HasExited,MainWindowTitle,Responding; throw 'missing settings'}
 if($window.Current.Name -ne "AI Meter Widget 설정"){throw "settings title"}
 $before=Read-Field used
 $target=if($before){'잔여율'}else{'사용률'}
 $radio=$window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,$target))
 $radio.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select()
 Pump-Messages 500
 $custom=$window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,'Antigravity'))
 $custom.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
 Pump-Messages 300
 if($states.ContainsKey('Antigravity')){throw 'disconnect'}
 if(!$radio.Current.IsEnabled){throw 'metric disabled with one AI selected'}
 $codex=$window.FindFirst([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,'Codex'))
 $codex.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
 Pump-Messages 300
 if($states.Count -ne 0 -or $radio.Current.IsEnabled){throw 'settings metric enabled with no AI selected'}
 $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
 Pump-Messages 1200
 if((Read-Field settings) -or !$w.Enabled){throw 'child not released'}
 if((Read-Field metric).Enabled -or (Read-Field refresh).Enabled -or (Read-Field refreshMenu).Enabled){throw 'widget controls enabled with no AI selected'}
 if($before -eq (Read-Field used)){throw 'change not applied'}
 $file=Read-Field config
 Invoke-Widget Save
 [IO.File]::AppendAllText($file,"external change")
 $beforeHash=(Get-FileHash -LiteralPath $file).Hash
 Invoke-Widget Save
 if(!(Read-Field configReadOnly) -or (Get-FileHash -LiteralPath $file).Hash -ne $beforeHash){throw 'External changes lost'}
 'Preview OK'
} finally {$w.Close();$w.Dispose()}
