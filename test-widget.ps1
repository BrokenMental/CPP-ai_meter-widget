# Windows PowerShell 5.1, STA. Writes only to bin and uses synthetic readings.
param([string]$OutDir='bin')
$ErrorActionPreference='Stop'
$previewDir=(New-Item -ItemType Directory -Force "$PSScriptRoot\$OutDir\build\previews").FullName
Add-Type -AssemblyName System.Windows.Forms,UIAutomationClient
[Windows.Forms.Application]::EnableVisualStyles()
$assembly=[Reflection.Assembly]::LoadFile("$PSScriptRoot\$OutDir\AiMeterWidget.Forms.exe")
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
 $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
 Pump-Messages 1200
 if((Read-Field settings) -or !$w.Enabled){throw 'child not released'}
 if($before -eq (Read-Field used)){throw 'change not applied'}
 $file=Read-Field config
 Invoke-Widget Save
 [IO.File]::AppendAllText($file,"external change")
 $beforeHash=(Get-FileHash -LiteralPath $file).Hash
 Invoke-Widget Save
 if(!(Read-Field configReadOnly) -or (Get-FileHash -LiteralPath $file).Hash -ne $beforeHash){throw 'External changes lost'}
 'Preview OK'
} finally {$w.Close();$w.Dispose()}
