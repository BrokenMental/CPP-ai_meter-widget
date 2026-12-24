param([string]$OutDir='bin',[switch]$TerminalTabs,[switch]$LocalHooks)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$previewDir=(New-Item -ItemType Directory -Force (Join-Path $OutDir 'build\previews')).FullName
function Test-MeterNodeMemory {
    $node=Get-Command node.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if(!$node){'Node process fixtures skipped (node.exe unavailable)';return}
    $root=(New-Item -ItemType Directory -Path (Join-Path $OutDir ("build\Node fixtures "+[guid]::NewGuid().ToString('N')))).FullName
    $children=@()
    $savedOptions=$env:NODE_OPTIONS
    try {
        $env:NODE_OPTIONS=$null
        $entries=@('node_modules\@anthropic-ai\claude-code\cli.js','node_modules\@openai\codex\bin\codex.js',
                   'node_modules\@github\copilot\npm-loader.js','ordinary.js')
        foreach($entry in $entries) {
            $file=Join-Path $root $entry
            New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null
            [IO.File]::WriteAllText($file,'global.sample=Buffer.alloc(12*1024*1024,1); require("fs").writeFileSync(__filename+".ready","ok"); setTimeout(()=>{},30000);')
            # The ordinary app mentions Claude's path as data, never as its entry point.
            $arguments='"'+$file+'" "'+(Join-Path $root $entries[0])+'"'
            $children+=Start-Process -FilePath $node.Source -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Hidden -PassThru
        }
        for($i=0;$i -lt 100;$i++){
            if(@($entries | Where-Object {!(Test-Path -LiteralPath (Join-Path $root ($_+'.ready')))}).Count -eq 0){break}
            Start-Sleep -Milliseconds 100
        }
        if($i -eq 100){throw 'Node memory fixtures did not start'}
        $ids=@($children | ForEach-Object {$_.Id})
        & "$OutDir\build\WidgetTest.exe" --node-fixtures @ids
        if($LASTEXITCODE){throw 'Node memory fixture classification failed'}
    } finally {
        $env:NODE_OPTIONS=$savedOptions
        foreach($child in $children){
            if(!$child.HasExited){$child.Kill();[void]$child.WaitForExit(2000)}
            $child.Dispose()
        }
    }
}
Test-MeterNodeMemory
Add-Type -AssemblyName System.Drawing,UIAutomationClient,UIAutomationTypes
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class MeterWindow {
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [StructLayout(LayoutKind.Sequential)]
 struct Payload {public IntPtr Kind; public int Bytes; public IntPtr Text;}
 [DllImport("user32.dll",EntryPoint="SendMessageW")]
 static extern IntPtr SendStatus(IntPtr w,int msg,IntPtr sender,ref Payload data);
 public static bool Relay(IntPtr w,string line) {
    var data=new Payload {Kind=new IntPtr(0x41494D31),Bytes=line.Length*2,Text=Marshal.StringToHGlobalUni(line)};
    try {return SendStatus(w,74,IntPtr.Zero,ref data)!=IntPtr.Zero;}
    finally {Marshal.FreeHGlobal(data.Text);}
 }
 [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr w,int index);
 [DllImport("user32.dll", EntryPoint="GetClassLongPtrW")] public static extern IntPtr GetClassLongPtr(IntPtr w,int index);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
 [DllImport("user32.dll",CharSet=CharSet.Unicode,EntryPoint="FindWindowW")] public static extern IntPtr ByClass(string cls,IntPtr title);
 [DllImport("user32.dll")] public static extern uint GetMenuItemID(IntPtr menu,int pos);
 [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w,int msg,IntPtr a,IntPtr b);
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr w,int msg,IntPtr a,IntPtr b);
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr w,out System.Drawing.Rectangle rect);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr w);
 [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr w);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr w,IntPtr dc,uint flags);
 [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr w);
 [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr w,IntPtr dc);
 [DllImport("gdi32.dll")] public static extern uint GetPixel(IntPtr dc,int x,int y);
}
'@ -ReferencedAssemblies System.Drawing
[void][MeterWindow]::SetProcessDPIAware()
function Send-MeterEvent([int]$Message,[int]$Code=0,[int]$Value=0) {
    [void][MeterWindow]::SendMessage($handle,$Message,[IntPtr]$Code,[IntPtr]$Value)
}
$scope=[System.Windows.Automation.TreeScope]::Descendants
$byId=[System.Windows.Automation.AutomationElement]::AutomationIdProperty
function Open-MeterSettings {
    Send-MeterEvent 0x111 1
    $parent=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
    $child=$null
    $ready=[System.Windows.Automation.PropertyCondition]::new($byId,'Transparency')
    for($i=0;$i -lt 50;$i++){
        Start-Sleep -Milliseconds 120
        if(!$child){
            $child=Get-CimInstance Win32_Process -Filter ("ParentProcessId="+$p.Id+" AND Name='AiMeterWidget.Forms.exe'")
            if(!$child){continue}
            $cond=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,[int]$child.ProcessId)
        }
        $window=$parent.FindFirst($scope,$cond)
        if(!$window){$window=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$cond)}
        if($window -and $window.FindFirst($scope,$ready)){return $window}
    }
    throw 'Settings window failed to become ready'
}
function Switch-MeterTheme([string]$Before,[string]$After){
    $dialog=Open-MeterSettings
    try {
        $options=@{}
        foreach($name in 'System','Light','Dark'){
            $theme=$dialog.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,($name+'Theme')))
            if(!$theme -or $theme.Current.IsOffscreen){throw "Missing theme $name"}
            $options[$name]=$theme.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
        }
        if(!$options[$Before].Current.IsSelected){throw "Expected initial theme $Before"}
        $options[$After].Select()
        Start-Sleep -Milliseconds 250
        if(!$options[$After].Current.IsSelected -or $options[$Before].Current.IsSelected){throw 'Theme switch failed'}
    } finally {
        $dialog.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
        for($i=0;$i -lt 50 -and ![MeterWindow]::IsWindowEnabled($handle);$i++){Start-Sleep -Milliseconds 100}
        if(![MeterWindow]::IsWindowEnabled($handle)){throw 'Previous settings window still open'}
    }
}
function Save-MeterPreview([string]$Name) {
    $rect=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$rect)
    $image=[Drawing.Bitmap]::new($rect.Width,$rect.Height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics=[Drawing.Graphics]::FromImage($image)
    $dc=$graphics.GetHdc()
    try {
        $flags=if($Name -like 'usage-*' -or $Name -in 'memory-widget','memory-all','memory-codex'){1}else{3}
        if(![MeterWindow]::PrintWindow($handle,$dc,$flags)){throw 'PrintWindow failed'}
    }
    finally {$graphics.ReleaseHdc($dc);$graphics.Dispose()}
    $image.Save("$previewDir\$Name.png",[Drawing.Imaging.ImageFormat]::Png)
    if($Name -in 'native-mini-single','native-mini-back'){
        # The live refresh progress bar in the footer advances between captures.
        $region=[Drawing.Rectangle]::new(0,0,$rect.Width,($rect.Height-[int](38*$rect.Width/260)))
        $body=$image.Clone($region,$image.PixelFormat)
        try {$body.Save("$previewDir\$Name-body.png",[Drawing.Imaging.ImageFormat]::Png)}
        finally {$body.Dispose()}
    }
    if($Name -in 'native-single','native-next','native-prev'){
        # Only the content should change when browsing providers.
        $top=[int](24*$rect.Width/240)
        $title=$image.Clone([Drawing.Rectangle]::new(0,0,$rect.Width,$top),$image.PixelFormat)
        try {$title.Save("$previewDir\$Name-header.png",[Drawing.Imaging.ImageFormat]::Png)}
        finally {$title.Dispose()}
        $region=[Drawing.Rectangle]::new(0,$top,$rect.Width,[int](94*$rect.Width/240))
        $strip=$image.Clone($region,$image.PixelFormat)
        try {$strip.Save("$previewDir\$Name-body.png",[Drawing.Imaging.ImageFormat]::Png)}
        finally {$strip.Dispose()}
    }
    $bg=$image.GetPixel(10,10)
    if($Name -in 'native-unread','native-read','native-working','native-complete'){
        $edge=$image.GetPixel([int](6*$rect.Width/316),[int](12*$rect.Width/316))
        if($edge.ToArgb() -ne $bg.ToArgb()){throw 'Unexpected task indicator beside widget title'}
    }
    $image.Dispose()
    if($Name.EndsWith('-light') -and $bg.R -lt 220){throw 'Expected light theme'}
    if($Name -eq 'native-system'){
        $appsLight=[Microsoft.Win32.Registry]::GetValue('HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize','AppsUseLightTheme',0)
        if(($bg.R -ge 220) -ne [bool]$appsLight){throw 'Windows app color mismatch'}
    }
    if($bg.R -eq 0){
        $surface=[MeterWindow]::GetDC($handle)
        try {throw "Empty $Name preview, visible $([MeterWindow]::IsWindowVisible($handle)), client pixel $([MeterWindow]::GetPixel($surface,10,10))"}
        finally {[void][MeterWindow]::ReleaseDC($handle,$surface)}
    }
    return $rect.Width
}
if([MeterWindow]::FindWindow('AiMeterNative','AI Meter Widget preview') -ne [IntPtr]::Zero){throw 'Preview already running'}
$p=Start-Process ".\$OutDir\AiMeterWidget.exe" -ArgumentList '--preview-long' -WindowStyle Hidden -PassThru
for($i=0;$i -lt 60;$i++){
    Start-Sleep -Milliseconds 100
    $handle=[MeterWindow]::FindWindow('AiMeterNative','AI Meter Widget preview')
    if($handle -ne [IntPtr]::Zero -or $p.HasExited){break}
}
if($handle -eq [IntPtr]::Zero){throw "Preview not found. Exit code $($p.ExitCode)"}
try {
    $small=[MeterWindow]::GetClassLongPtr($handle,-34)
    if(!$small.ToInt64()){throw 'Small icon missing'}
    $bitmap=[Drawing.Icon]::FromHandle($small).ToBitmap()
    try {
        $white=$bitmap.GetPixel([Math]::Floor($bitmap.Width*0.20),[Math]::Floor($bitmap.Height*0.50))
        $bar=$bitmap.GetPixel([Math]::Floor($bitmap.Width*0.53),[Math]::Floor($bitmap.Height*0.69))
        $band=$bitmap.GetPixel([Math]::Floor($bitmap.Width*0.82),[Math]::Floor($bitmap.Height*0.06))
        if($white.R -lt 175 -or $white.B -lt 175){throw 'A missing'}
        if($bar.B -lt 175 -or $bar.R -ge $bar.B){throw 'I missing'}
        if($band.B -lt 175 -or $band.R -ge $band.B){throw 'Meter scale missing'}
        $bitmap.Save("$previewDir\native-tray.png",[Drawing.Imaging.ImageFormat]::Png)
    } finally {$bitmap.Dispose()}
    Save-MeterPreview 'native-long-only' | Out-Null
    if(![MeterWindow]::Relay($handle,"work`tshort`tc`tDemo`t3")){throw 'Regular task dropped'}
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-split-working' | Out-Null
    foreach($id in 1..4){
        if(![MeterWindow]::Relay($handle,"done`tnote$id`td`tDemo`t$($id+4)")){throw 'Split notice dropped'}
    }
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-split-expanded' | Out-Null
    Send-MeterEvent 0x100 27
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-split' | Out-Null
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 300
    Save-MeterPreview 'native-split-pass' | Out-Null
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 300
    foreach($id in 'long-a','Claude:long-b','short','note1','note2','note3','note4'){
        if(![MeterWindow]::Relay($handle,"end`t$id`t`tDemo`t20")){throw 'Split preview cleanup failed'}
    }
    Start-Sleep -Milliseconds 150
    $full=Save-MeterPreview 'native-full'
    Send-MeterEvent 0x8006 0
    foreach($view in 'full','mini','simple'){
        Start-Sleep -Milliseconds 200
        Save-MeterPreview "offline-$view" | Out-Null
        Send-MeterEvent 0x100 77
    }
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 250
    Save-MeterPreview 'offline-pass' | Out-Null
    Send-MeterEvent 0x111 5
    Send-MeterEvent 0x8006 1
    Start-Sleep -Milliseconds 250
    if((Save-MeterPreview 'network-restored') -ne $full){throw 'View not restored after offline preview'}
    if((Get-FileHash "$previewDir\offline-full.png").Hash -eq (Get-FileHash "$previewDir\network-restored.png").Hash){throw 'Offline display missing'}
    'Offline and restored UI previews passed'
    if($LocalHooks) {
        $worker=[Reflection.Assembly]::LoadFile((Resolve-Path "$OutDir\AiMeterWidget.Forms.exe").Path).GetType('Worker')
        $flags=[Reflection.BindingFlags]'Static,NonPublic'
        foreach($name in 'codex','claude'){
            $payload=[IO.File]::ReadAllText((Resolve-Path "$OutDir\$name-event.json").Path)
            $time=[DateTime]::UtcNow.ToFileTimeUtc()
            if($name -eq 'codex'){$line=$worker.GetMethod('CodexStatusLine',$flags).Invoke($null,@($payload,$time))}
            else {$line=$worker.GetMethod('TerminalStatusLine',$flags).Invoke($null,@('--claude-hook',$payload,$time))}
            if($line -notlike "done`t*" -or ![MeterWindow]::Relay($handle,$line)){throw "$name local Stop failed"}
            $key=$line.Split("`t")[1]
            if(![MeterWindow]::Relay($handle,"end`t$key`t`tDemo`t$($time+1)")){throw "$name Stop cleanup failed"}
        }
        'Codex and Claude local Stop fixtures passed'
    }
    Send-MeterEvent 0x111 10
    $panel=[MeterWindow]::ByClass('AiMeterUsagePreview',[IntPtr]::Zero)
    if(!$panel.ToInt64()){throw 'Usage window missing'}
    & {
        $handle=$panel
        $factor=(Save-MeterPreview 'usage-hours')/640
        foreach($span in 'days','weeks','pattern'){
            Send-MeterEvent 0x100 39
            Save-MeterPreview "usage-$span" | Out-Null
        }
        Send-MeterEvent 0x201 1 ([int](68*$factor)*65536+[int](80*$factor))
        Save-MeterPreview 'usage-balance' | Out-Null
        Send-MeterEvent 0x100 27
    }
    if([MeterWindow]::IsWindowVisible($panel)){throw 'Usage window still open'}
    $hashes=foreach($name in 'hours','days','weeks','pattern','balance'){(Get-FileHash "$previewDir\usage-$name.png").Hash}
    if(($hashes | Sort-Object -Unique).Count -ne 5){throw 'Usage plots did not change'}
    'Usage periods and unit selection passed'
    Send-MeterEvent 0x111 9
    $panel=[MeterWindow]::ByClass('AiMeterMemoryPreview',[IntPtr]::Zero)
    if($panel -eq [IntPtr]::Zero){throw 'Memory window missing'}
    Start-Sleep -Milliseconds 250
    & {
        $handle=$panel
        $factor=(Save-MeterPreview 'memory-widget')/480
        Send-MeterEvent 0x201 1 ([int](48*$factor)*65536+[int](205*$factor))
        Save-MeterPreview 'memory-all' | Out-Null
        Send-MeterEvent 0x201 1 ([int](365*$factor)*65536+[int](56*$factor))
        Send-MeterEvent 0x100 37
        Save-MeterPreview 'memory-codex' | Out-Null
        Send-MeterEvent 0x100 27
    }
    if([MeterWindow]::IsWindowVisible($panel)){throw 'Memory window still open'}
    if((Get-FileHash "$previewDir\memory-all.png").Hash -eq (Get-FileHash "$previewDir\memory-codex.png").Hash){throw 'Graph did not change'}
    $stamp=[DateTime]::UtcNow.ToFileTimeUtc()
    if(![MeterWindow]::Relay($handle,"input`tsession`tturn`tProject`t$($stamp-1200000000)")){throw 'Codex input event dropped'}
    Save-MeterPreview 'native-unread' | Out-Null
    function Get-MeterHeight {
        $bounds=[Drawing.Rectangle]::Empty
        [void][MeterWindow]::GetClientRect($handle,[ref]$bounds)
        return $bounds.Height
    }
    $scale=$full/316
    $memoryHeight=20
    $one=Get-MeterHeight
    if(![MeterWindow]::Relay($handle,"done`tClaude:demo`ta`tDashboard`t$($stamp-600000000)")){throw 'Second alert dropped'}
    if((Get-MeterHeight) -le $one+70*$scale){throw 'Two alerts did not expand'}
    if(![MeterWindow]::Relay($handle,"approval`tthird`tb`tClient`t$stamp")){throw 'Third alert dropped'}
    $expanded=Get-MeterHeight
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-task-list' | Out-Null
    Start-Sleep -Milliseconds 2950
    $stack=Get-MeterHeight
    if([Math]::Abs($stack-$one-6*$scale) -gt 1){throw 'Alert preview did not fold'}
    Start-Sleep -Milliseconds 550
    Save-MeterPreview 'native-task-stack' | Out-Null
    Send-MeterEvent 0x201 1 (($stack-[int]((60+$memoryHeight)*$scale))*65536+[int](60*$scale))
    Start-Sleep -Milliseconds 3200
    if((Get-MeterHeight) -ne $expanded){throw 'Manual task list folded'}
    Send-MeterEvent 0x201 1 (($expanded-[int]((138+$memoryHeight)*$scale))*65536+[int](290*$scale))
    if([Math]::Abs((Get-MeterHeight)-$expanded+40*$scale) -gt 1){throw 'Read failed'}
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-task-next' | Out-Null
    Send-MeterEvent 0x111 5
    $compact=Get-MeterHeight
    if(![MeterWindow]::Relay($handle,"error`tfourth`tc`tDesktop`t$($stamp+1)")){throw 'Compact alert dropped'}
    if([Math]::Abs((Get-MeterHeight)-$compact-3*$scale) -gt 1){throw 'Compact list expanded'}
    Start-Sleep -Milliseconds 650
    Save-MeterPreview 'native-task-pass' | Out-Null
    Send-MeterEvent 0x111 5
    foreach($id in 'Claude:demo','third','fourth'){
        if(![MeterWindow]::Relay($handle,"end`t$id`t`tDemo`t$($stamp+2)")){throw 'Cleanup failed'}
    }
    if((Get-MeterHeight) -ne $one){throw 'Single row not restored'}
    Send-MeterEvent 0x111 100
    if([Math]::Abs($one-(Get-MeterHeight)-34*$scale) -gt 1){throw 'Read row still visible'}
    Save-MeterPreview 'native-read' | Out-Null
    if(![MeterWindow]::Relay($handle,"end`tsession`t`tProject`t$($stamp+3)")){throw 'Codex session close dropped'}
    if(![MeterWindow]::Relay($handle,"work`tsecond`tturn`tAI Meter`t3")){throw 'Work event dropped'}
    if((Get-MeterHeight) -ne $one){throw 'Working row missing'}
    Save-MeterPreview 'native-working' | Out-Null
    Start-Sleep -Milliseconds 1200
    Save-MeterPreview 'native-elapsed' | Out-Null
    if((Get-FileHash "$previewDir\native-working.png").Hash -eq (Get-FileHash "$previewDir\native-elapsed.png").Hash){throw 'Task time failed to advance'}
    if(![MeterWindow]::Relay($handle,"done`tsecond`tturn`tAI Meter`t4")){throw 'Done event dropped'}
    Save-MeterPreview 'native-complete' | Out-Null
    Start-Sleep -Milliseconds 650
    Save-MeterPreview 'native-complete-rest' | Out-Null
    if(![MeterWindow]::Relay($handle,"work`tparallel`tturn`tOther`t5")){throw 'Concurrent work dropped'}
    Save-MeterPreview 'native-unread-running' | Out-Null
    if([MeterWindow]::Relay($handle,"work`tsecond`tolder`tAI Meter`t6")){throw 'Unrelated turn resumed'}
    if(![MeterWindow]::Relay($handle,"work`tsecond`tturn`tAI Meter`t7")){throw 'Same turn did not resume'}
    if(![MeterWindow]::Relay($handle,"end`tparallel`t`tOther`t8")){throw 'Concurrent session close dropped'}
    Send-MeterEvent 0x111 100
    if((Get-MeterHeight) -ne $one){throw 'Resumed work disappeared with read notifications'}
    Save-MeterPreview 'native-same-turn-resumed' | Out-Null
    if(![MeterWindow]::Relay($handle,"done`tsecond`tturn`tAI Meter`t9")){throw 'Final completion dropped'}
    Send-MeterEvent 0x111 100
    if([Math]::Abs($one-(Get-MeterHeight)-34*$scale) -gt 1){throw 'Completed row still visible'}
    if(![MeterWindow]::Relay($handle,"end`tsecond`t`tAI Meter`t10")){throw 'Session close dropped'}
    Send-MeterEvent 0x111 5
    Switch-MeterTheme Dark System
    Send-MeterEvent 0x1A
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-system' | Out-Null
    Switch-MeterTheme System Light
    Start-Sleep -Milliseconds 200
    $passWidth=Save-MeterPreview 'native-pass-light'
    $emptyPass=Get-MeterHeight
    if($TerminalTabs){& "$PSScriptRoot\test-terminal-tabs.ps1"}
    foreach($id in 'one','two'){
        if(![MeterWindow]::Relay($handle,"done`t$id`tturn`tDemo`t$stamp")){throw 'Light alert dropped'}
        if($id -eq 'one'){
            Start-Sleep -Milliseconds 650
            Save-MeterPreview 'native-task-single' | Out-Null
        }
    }
    Start-Sleep -Milliseconds 650
    Save-MeterPreview 'native-task-pass-light' | Out-Null
    if([Math]::Abs((Get-MeterHeight)-$emptyPass-37*$scale) -gt 1){throw 'Compact two-card stack missing'}
    Send-MeterEvent 0x111 100
    if((Get-MeterHeight) -ne $emptyPass){throw 'Compact read row still visible'}
    foreach($id in 'one','two'){
        if(![MeterWindow]::Relay($handle,"end`t$id`t`tDemo`t$($stamp+1)")){throw 'Light cleanup failed'}
    }
    if([Math]::Abs($passWidth-260*$full/316) -gt 1){throw 'Full to compact'}
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 200
    if((Save-MeterPreview 'native-full-light') -ne $full){throw 'Full restore'}
    Switch-MeterTheme Light Dark
    $bounds=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$bounds)
    $sliderY=($bounds.Height-[int]((21+$memoryHeight)*$scale))*65536
    $leftPoint=$sliderY+[int](21*$full/316)
    Send-MeterEvent 0x201 1 $leftPoint
    Send-MeterEvent 0x200 1 ($sliderY+[int](74*$full/316))
    Start-Sleep -Milliseconds 160
    Save-MeterPreview 'native-slider' | Out-Null
    Send-MeterEvent 0x200 1 $leftPoint
    Send-MeterEvent 0x202 0 $leftPoint
    # Open the first card's interval menu without moving the user's pointer.
    $x=[int](88*$full/316)
    $y=[int](50*$full/316)
    [void][MeterWindow]::PostMessage($handle,0x201,[IntPtr]1,[IntPtr]($y*65536+$x))
    Start-Sleep -Milliseconds 350
    $menuCondition=[System.Windows.Automation.AndCondition]::new(
        [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$p.Id),
        [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ClassNameProperty,'#32768'))
    $menu=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$menuCondition)
    if(!$menu){throw 'Interval menu'}
    $popup=[IntPtr]$menu.Current.NativeWindowHandle
    $items=[MeterWindow]::SendMessage($popup,0x1E1,[IntPtr]::Zero,[IntPtr]::Zero)
    $choices=(0..4 | ForEach-Object {[MeterWindow]::GetMenuItemID($items,$_)}) -join ','
    if($choices -ne '1,3,5,10,15'){throw "Interval choices $choices"}
    foreach($key in 35,13){[void][MeterWindow]::PostMessage($handle,0x100,[IntPtr]$key,[IntPtr]::Zero)}
    Start-Sleep -Milliseconds 300
    Send-MeterEvent 0x100 32
    Start-Sleep -Milliseconds 550
    Send-MeterEvent 0x100 77
    Start-Sleep -Milliseconds 200
    $mini=Save-MeterPreview 'native-mini'
    if($full -le $mini){throw 'Mini mode'}
    $miniScope=[int](194*$mini/260)+65536*[int](12*$mini/260)
    Send-MeterEvent 0x201 1 $miniScope
    Send-MeterEvent 0x201 1 ([int](252*$mini/260)+65536*[int](54*$mini/260))
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-mini-single' | Out-Null
    $dots=[int](245*$mini/260)+65536*[int](12*$mini/260)
    [void][MeterWindow]::PostMessage($handle,0x201,[IntPtr]1,[IntPtr]$dots)
    Start-Sleep -Milliseconds 350
    $menu=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$menuCondition)
    if(!$menu){throw 'Widget menu unavailable'}
    $items=[MeterWindow]::SendMessage([IntPtr]$menu.Current.NativeWindowHandle,0x1E1,[IntPtr]::Zero,[IntPtr]::Zero)
    $widgetCommands=0..10 | ForEach-Object {[MeterWindow]::GetMenuItemID($items,$_)}
    if($widgetCommands[8] -ne 11){throw 'Quota reset menu missing'}
    if($widgetCommands[7] -ne 10){throw 'Usage menu missing'}
    if($widgetCommands[6] -ne 9){throw 'Memory menu missing'}
    if($widgetCommands[1] -ne 5 -or $widgetCommands[3] -ne 2){throw 'Widget pass-through or refresh missing'}
    Send-MeterEvent 0x1F
    Start-Sleep -Milliseconds 150
    Send-MeterEvent 0x111 $widgetCommands[1]
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-mini-pass' | Out-Null
    $compact=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$compact)
    if([Math]::Abs($compact.Height-(72+$memoryHeight)*$mini/260) -gt 1){throw 'Mini pass-through height'}
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-mini-back' | Out-Null
    if((Get-FileHash "$previewDir\native-mini-single-body.png").Hash -ne (Get-FileHash "$previewDir\native-mini-back-body.png").Hash){throw 'Mini restore'}
    Send-MeterEvent 0x201 1 $miniScope
    $metricPoint=[int](119*$mini/260)+65536*[int](12*$mini/260)
    Send-MeterEvent 0x201 1 $metricPoint
    Start-Sleep -Milliseconds 550
    Save-MeterPreview 'native-mini-remaining' | Out-Null
    if((Get-FileHash "$previewDir\native-mini.png").Hash -eq (Get-FileHash "$previewDir\native-mini-remaining.png").Hash){throw 'Mini metric'}
    $before=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$before)
    $foldPoint=[int](224*$mini/260)+65536*[int](124*$mini/260)
    Send-MeterEvent 0x201 1 $foldPoint
    $after=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$after)
    if($after.Height -ge $before.Height){throw 'Collapse'}
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-folded' | Out-Null
    Send-MeterEvent 0x201 1 $foldPoint
    [void][MeterWindow]::GetClientRect($handle,[ref]$after)
    if($after.Height -ne $before.Height){throw 'Expand'}
    Send-MeterEvent 0x100 77
    Start-Sleep -Milliseconds 250
    $simple=Save-MeterPreview 'native-simple-remaining'
    Switch-MeterTheme Dark Light
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-simple-light' | Out-Null
    Send-MeterEvent 0x111 5
    Start-Sleep -Milliseconds 200
    if((Save-MeterPreview 'native-simple-pass') -ne $passWidth){throw 'Simple to compact'}
    Send-MeterEvent 0x111 5
    Switch-MeterTheme Light Dark
    Start-Sleep -Milliseconds 200
    if((Save-MeterPreview 'native-simple-back') -ne $simple){throw 'Simple restore'}
    Send-MeterEvent 0x201 1 ([int](119*$simple/240)+65536*[int](12*$simple/240))
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-simple' | Out-Null
    if((Get-FileHash "$previewDir\native-simple.png").Hash -eq (Get-FileHash "$previewDir\native-simple-remaining.png").Hash){throw 'Simple metric'}
    $scopePoint=[int](174*$simple/240)+65536*[int](12*$simple/240)
    Send-MeterEvent 0x201 1 $scopePoint
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-single' | Out-Null
    $infoY=65536*[int](71*$simple/240)
    Send-MeterEvent 0x201 1 ([int](229*$simple/240)+$infoY)
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-next' | Out-Null
    if((Get-FileHash "$previewDir\native-single-header.png").Hash -ne (Get-FileHash "$previewDir\native-next-header.png").Hash){throw 'Title changed with AI'}
    if((Get-FileHash "$previewDir\native-single-body.png").Hash -eq (Get-FileHash "$previewDir\native-next-body.png").Hash){throw 'Next AI'}
    Send-MeterEvent 0x201 1 ([int](11*$simple/240)+$infoY)
    Start-Sleep -Milliseconds 150
    Save-MeterPreview 'native-prev' | Out-Null
    if((Get-FileHash "$previewDir\native-single-body.png").Hash -ne (Get-FileHash "$previewDir\native-prev-body.png").Hash){throw 'Previous AI'}
    Send-MeterEvent 0x201 1 $scopePoint
    $periodPoint=[int](167*$simple/240)+65536*[int](88*$simple/240)
    Send-MeterEvent 0x201 1 $periodPoint
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-five' | Out-Null
    if((Get-FileHash "$previewDir\native-simple.png").Hash -eq (Get-FileHash "$previewDir\native-five.png").Hash){throw 'Period switch'}
    Send-MeterEvent 0x201 1 $periodPoint
    Start-Sleep -Milliseconds 150
    Send-MeterEvent 0x20A (-120*65536)
    Start-Sleep -Milliseconds 200
    Save-MeterPreview 'native-simple-right' | Out-Null
    if((Get-FileHash "$previewDir\native-simple.png").Hash -eq (Get-FileHash "$previewDir\native-simple-right.png").Hash){throw 'Horizontal scroll'}
    Send-MeterEvent 0x20E (-120*65536)
    Send-MeterEvent 0x100 77
    Start-Sleep -Milliseconds 150
    if((Save-MeterPreview 'native-restored') -ne $full){throw 'Return to full'}
    Send-MeterEvent 0x100 77
    Send-MeterEvent 0x218 4
    Send-MeterEvent 0x2B1 7
    Send-MeterEvent 0x218 18
    Send-MeterEvent 0x2B1 8
    Send-MeterEvent 0x111 3
    if([MeterWindow]::IsWindowVisible($handle)){throw 'Hide'}
    Send-MeterEvent 0x8001 0 0x202
    if(![MeterWindow]::IsWindowVisible($handle)){throw 'Restore'}
    Send-MeterEvent 0x100 39
    Send-MeterEvent 0x111 5
    if(!([MeterWindow]::GetWindowLongW($handle,-20) -band 0x20)){throw 'Click through off'}
    Switch-MeterTheme Dark Light
    $window=Open-MeterSettings
    $openTab=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'OpenCodexTab'))
    $connect=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'ConnectAi'))
    if($openTab -or !$connect){throw 'Expected only the batch alert button'}
    function Get-MemoryChoice([string]$name) {
        $radio=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,"Memory$name"))
        if(!$radio -or $radio.Current.IsOffscreen){throw "Missing memory option $name"}
        $radio.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
    }
    if(!(Get-MemoryChoice Widget).Current.IsSelected -or !(Get-MemoryChoice Size).Current.IsSelected){throw 'Memory defaults'}
    function Get-LevelControl([string]$id) {
        $element=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,$id))
        if(!$element){throw "Missing memory color control $id"}
        return $element
    }
    function Open-LevelPanel {
        $panel=(Get-LevelControl MemoryColors).GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern)
        $panel.Expand()
        Start-Sleep -Milliseconds 250
        return $panel
    }
    $levelPanel=Open-LevelPanel
    (Get-LevelControl Delay30).GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select()
    & { $handle=[IntPtr]$window.Current.NativeWindowHandle; Save-MeterPreview 'memory-colors' | Out-Null }
    $valuePattern=[System.Windows.Automation.ValuePattern]::Pattern
    $invokePattern=[System.Windows.Automation.InvokePattern]::Pattern
    function Invoke-MeterLevelApply {
        for($i=0;$i -lt 40;$i++){
            $button=Get-LevelControl LevelApply
            if($button.Current.IsEnabled){
                $button.GetCurrentPattern($invokePattern).Invoke()
                return
            }
            Start-Sleep -Milliseconds 50
        }
        throw 'Memory threshold apply remained disabled after valid input'
    }
    $first=(Get-LevelControl WidgetYellow).GetCurrentPattern($valuePattern)
    if($first.Current.Value -ne '50'){throw 'Unexpected widget threshold'}
    $first.SetValue('100')
    if((Get-LevelControl LevelApply).Current.IsEnabled){throw 'Equal thresholds accepted'}
    $first.SetValue('20')
    $last=(Get-LevelControl PCRed).GetCurrentPattern($valuePattern)
    $last.SetValue('101')
    if((Get-LevelControl LevelApply).Current.IsEnabled){throw 'Invalid PC percentage accepted'}
    $last.SetValue('95')
    Invoke-MeterLevelApply
    Start-Sleep -Milliseconds 300
    $levelPanel.Collapse()
    $withMemory=Get-MeterHeight
    (Get-MemoryChoice Off).Select()
    Start-Sleep -Milliseconds 300
    if([Math]::Abs($withMemory-(Get-MeterHeight)-$memoryHeight*$scale) -gt 1){throw 'Memory row still visible'}
    (Get-MemoryChoice AI).Select()
    (Get-MemoryChoice PC).Select()
    (Get-MemoryChoice Percent).Select()
    Start-Sleep -Milliseconds 300
    if($withMemory -ne (Get-MeterHeight)){throw 'Memory row not restored'}
    function Get-PulseChoice([string]$key,[int]$seconds) {
        $radio=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,"$key-$seconds"))
        if(!$radio -or $radio.Current.IsOffscreen){throw "Missing option $key-$seconds"}
        $radio.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
    }
    foreach($key in 'widgetPulse','trayPulse'){
        foreach($seconds in 0,5,10,30,-1){[void](Get-PulseChoice $key $seconds)}
        if(!(Get-PulseChoice $key -1).Current.IsSelected){throw "Unexpected default for $key"}
    }
    (Get-PulseChoice 'widgetPulse' 5).Select()
    (Get-PulseChoice 'trayPulse' 30).Select()
    Start-Sleep -Milliseconds 300
    $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
    for($i=0;$i -lt 50 -and ![MeterWindow]::IsWindowEnabled($handle);$i++){Start-Sleep -Milliseconds 100}
    $window=Open-MeterSettings
    if(!(Get-MemoryChoice PC).Current.IsSelected -or !(Get-MemoryChoice Percent).Current.IsSelected){throw 'Lost memory preferences'}
    $levelPanel=Open-LevelPanel
    if(!(Get-LevelControl Delay30).GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Current.IsSelected){throw 'Lost delay'}
    $first=(Get-LevelControl WidgetYellow).GetCurrentPattern($valuePattern)
    $last=(Get-LevelControl PCRed).GetCurrentPattern($valuePattern)
    if($first.Current.Value -ne '20' -or $last.Current.Value -ne '95'){throw 'Lost color thresholds'}
    (Get-LevelControl LevelReset).GetCurrentPattern($invokePattern).Invoke()
    Start-Sleep -Milliseconds 200
    if($first.Current.Value -ne '50' -or $last.Current.Value -ne '90'){throw 'Threshold reset failed'}
    if(!(Get-LevelControl Delay0).GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Current.IsSelected){throw 'Delay reset failed'}
    Invoke-MeterLevelApply
    Start-Sleep -Milliseconds 200
    $levelPanel.Collapse()
    'Memory threshold validation, apply, reopen and reset passed'
    (Get-MemoryChoice Widget).Select()
    (Get-MemoryChoice Size).Select()
    if(!(Get-PulseChoice 'widgetPulse' 5).Current.IsSelected -or !(Get-PulseChoice 'trayPulse' 30).Current.IsSelected){
        throw 'Separate pulse choices did not survive reopening settings'
    }
    $sound=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'AlertSound'))
    $soundToggle=$sound.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern)
    $originalSound=[int]$soundToggle.Current.ToggleState
    $soundToggle.Toggle()
    Start-Sleep -Milliseconds 300
    if([MeterWindow]::SendMessage($handle,0x8005,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32() -eq $originalSound){throw 'Sound did not reach widget'}
    Send-MeterEvent 0x111 114
    Start-Sleep -Milliseconds 300
    if([int]$soundToggle.Current.ToggleState -ne $originalSound){throw 'Sound did not reach settings'}
    $pass=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'PassThrough'))
    $toggle=$pass.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern)
    if([int]$toggle.Current.ToggleState -ne 1){throw 'Settings missed initial pass-through state'}
    $toggle.Toggle()
    Start-Sleep -Milliseconds 300
    if([MeterWindow]::GetWindowLongW($handle,-20) -band 0x20){throw 'Settings did not disable pass-through'}
    [void][MeterWindow]::PostMessage($handle,0x8001,[IntPtr]::Zero,[IntPtr]0x205)
    Start-Sleep -Milliseconds 350
    $menu=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$menuCondition)
    if(!$menu){throw 'Tray menu unavailable while settings open'}
    $items=[MeterWindow]::SendMessage([IntPtr]$menu.Current.NativeWindowHandle,0x1E1,[IntPtr]::Zero,[IntPtr]::Zero)
    if([MeterWindow]::GetMenuState($items,5,0) -band 8){throw 'Tray checkmark out of sync'}
    $trayCommands=0..10 | ForEach-Object {[MeterWindow]::GetMenuItemID($items,$_)}
    if(($trayCommands -join ',') -ne ($widgetCommands -join ',')){throw 'Widget and tray menus differ'}
    # Dispatch the menu's actual command without moving the user's pointer.
    $command=[MeterWindow]::GetMenuItemID($items,1)
    if($command -ne 5){throw 'Missing tray pass-through action'}
    Send-MeterEvent 0x1F
    Start-Sleep -Milliseconds 150
    Send-MeterEvent 0x111 $command
    Start-Sleep -Milliseconds 400
    if([int]$toggle.Current.ToggleState -ne 1 -or !([MeterWindow]::GetWindowLongW($handle,-20) -band 0x20)){throw 'Tray did not update settings'}
    if([MeterWindow]::IsWindowEnabled($handle)){throw 'Dialog owner no longer disabled'}
    $slider=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'Transparency'))
    $percent=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'TransparencyValue'))
    $range=$slider.GetCurrentPattern([System.Windows.Automation.RangeValuePattern]::Pattern)
    if($range.Current.Value -ne 1 -or $percent.Current.Name -ne '1%'){throw 'Initial transparency'}
    $range.SetValue(40)
    Start-Sleep -Milliseconds 450
    # Preview reports the opacity of the last successful per-pixel composition.
    $alpha=[MeterWindow]::SendMessage($handle,0x8007,[IntPtr]::Zero,[IntPtr]::Zero).ToInt32()
    if($alpha -ne 153 -or $percent.Current.Name -ne '40%'){throw "Transparency update $alpha"}
    $range.SetValue(0)
    $list=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'SourceList'))
    $count=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,'Count'))
    $scroll=$list.GetCurrentPattern([System.Windows.Automation.ScrollPattern]::Pattern)
    if(!$scroll.Current.VerticallyScrollable -or [Math]::Abs($scroll.Current.VerticalViewSize-400/7) -gt 1){throw 'Expected four visible AI rows'}
    $listTop=$list.Current.BoundingRectangle.Top
    $scroll.SetScrollPercent(-1,100)
    Start-Sleep -Milliseconds 250
    $last=$list.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,'GitHub Copilot'))
    if(!$last -or $last.Current.IsOffscreen -or !$last.Current.HelpText -or $scroll.Current.VerticalScrollPercent -lt 99){throw 'Last AI row or help unavailable'}
    if($list.Current.BoundingRectangle.Top -ne $listTop){throw 'AI scroll moved the settings page'}
    $scroll.SetScrollPercent(-1,0)
    Start-Sleep -Milliseconds 250
    if($count.Current.Name -notlike '2 / 7*'){throw 'Initial AI count'}
    $item=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,'Antigravity'))
    $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
    Start-Sleep -Milliseconds 200
    if($count.Current.Name -notlike '1 / 7*'){throw 'Updated AI count'}
    $alertId=[System.Windows.Automation.PropertyCondition]::new($byId,'Alert-Antigravity')
    $alert=$list.FindFirst($scope,$alertId)
    if($alert -and !$alert.Current.IsOffscreen){throw 'Alert action still visible after OFF'}
    $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
    Start-Sleep -Milliseconds 300
    $alert=$list.FindFirst($scope,$alertId)
    if(!$alert -or $alert.Current.IsOffscreen -or !$alert.Current.Name){throw 'No alert action after ON'}
    if($alert.Current.BoundingRectangle.Right -gt $item.Current.BoundingRectangle.Right-45){throw 'Alert action overlaps switch'}
    $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
    Start-Sleep -Milliseconds 200
    $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
    for($i=0;$i -lt 50 -and ![MeterWindow]::IsWindowEnabled($handle);$i++){Start-Sleep -Milliseconds 100}
    if(![MeterWindow]::IsWindowEnabled($handle)){throw 'Owner not enabled'}
    if(!([MeterWindow]::GetWindowLongW($handle,-20) -band 0x20)){throw 'Settings reset click through'}
    Send-MeterEvent 0x111 5
    if([MeterWindow]::GetWindowLongW($handle,-20) -band 0x20){throw 'Click through still on'}
    $rect=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$rect)
    if($rect.Height -ge $mini){throw 'Settings did not reach widget'}
    # Only these two CLI paths are active. Both use disposable personal settings.
    $fixture=(New-Item -ItemType Directory -Path (Join-Path $previewDir ([guid]::NewGuid().ToString('N')))).FullName
    foreach($cli in 'claude','copilot'){[IO.File]::WriteAllText("$fixture\$cli.cmd",'@exit /b 1')}
    $testScript=Join-Path $PSScriptRoot 'test-alerts.ps1'
    $info=[Diagnostics.ProcessStartInfo]::new('powershell.exe',
        ('-NoProfile -STA -File "'+$testScript+'" -OutDir "'+$OutDir+'" -Fixture "'+$fixture+'" -OwnerId '+$p.Id+' -Window '+$handle))
    $info.CreateNoWindow=$true
    $info.UseShellExecute=$false
    $info.EnvironmentVariables['PATH']=$fixture+';'+$env:PATH
    $info.EnvironmentVariables['CLAUDE_CONFIG_DIR']=$fixture
    $info.EnvironmentVariables['COPILOT_HOME']=$fixture
    $batch=[Diagnostics.Process]::Start($info)
    try {
        # A tooltip can belong to the same process. Only search settings windows.
        $condition=[System.Windows.Automation.AndCondition]::new(
            [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$batch.Id),
            [System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::Window))
        function Find-BatchControl([string]$id,[bool]$enabled=$true) {
            for($attempt=0;$attempt -lt 60;$attempt++){
                Start-Sleep -Milliseconds 100
                $element=$parentElement.FindFirst($scope,$condition)
                if(!$element){$element=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$condition)}
                if(!$element){continue}
                $control=$element.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new($byId,$id))
                if($control -and $control.Current.IsOffscreen){
                    $scrollItem=$null
                    if($control.TryGetCurrentPattern([System.Windows.Automation.ScrollItemPattern]::Pattern,[ref]$scrollItem)){$scrollItem.ScrollIntoView()}
                }
                if($control -and !$control.Current.IsOffscreen -and $control.Current.IsEnabled -eq $enabled){return $control}
            }
            Save-BatchPreview 'batch-failure'
            throw "Missing batch control $id (found=$([bool]$control), offscreen=$($control.Current.IsOffscreen), enabled=$($control.Current.IsEnabled))"
        }
        function Invoke-BatchControl([string]$id) {
            (Find-BatchControl $id).GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
            Start-Sleep -Milliseconds 400
        }
        function Save-BatchPreview([string]$name) {
            $childWindow=$parentElement.FindFirst($scope,$condition)
            if(!$childWindow){$childWindow=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$condition)}
            $handle=[IntPtr]$childWindow.Current.NativeWindowHandle
            [void](Save-MeterPreview $name)
        }
        $parentElement=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
        $approve=Find-BatchControl 'Approve'
        if($approve.Current.Name -notlike '2*'){throw 'Wrong provider count'}
        Start-Sleep -Milliseconds 250
        Save-BatchPreview 'batch-consent'
        Invoke-BatchControl 'Decline'
        if((Find-BatchControl 'AlertHint').Current.Name -notlike '*업데이트 실패*사용 중*다시 시도*'){throw 'No update remedy in settings'}
        $copilotFile="$fixture\hooks\ai-meter-widget.json"
        $relay="$fixture\local\hooks\AiMeterWidget.Forms.exe"
        if((Test-Path $relay) -or (Test-Path "$fixture\settings.json") -or (Test-Path $copilotFile)){throw 'Consent wrote files before approval'}
        Invoke-BatchControl 'ConnectAi'
        $approve=Find-BatchControl 'Approve'
        [IO.File]::WriteAllText("$fixture\settings.json",'{')
        Invoke-BatchControl 'Approve'
        [void](Find-BatchControl 'ConnectAi')
        if((Find-BatchControl 'AlertHint').Current.Name -notlike '*Claude Code*다시 누르세요*'){throw 'No failed provider remedy'}
        Save-BatchPreview 'batch-results'
        if(!(Test-Path $copilotFile) -or [IO.File]::ReadAllText("$fixture\settings.json") -ne '{'){throw 'Partial failure handling'}
        [IO.File]::WriteAllText("$fixture\settings.json",'{}')
        Invoke-BatchControl 'ConnectAi'
        if((Find-BatchControl 'Approve').Current.Name -notlike '1*'){throw 'Already connected provider repeated'}
        Invoke-BatchControl 'Approve'
        [void](Find-BatchControl 'ConnectAi' $false)
        Save-BatchPreview 'batch-complete'
        if(!([IO.File]::ReadAllText("$fixture\settings.json") | ConvertFrom-Json).hooks.Stop){throw 'Retry failed'}
        if(!(Test-Path $relay)){throw 'Missing fixed relay'}
        Invoke-BatchControl 'DisconnectAi'
        Invoke-BatchControl 'Decline'
        if(!(Test-Path $relay)){throw 'Removal before consent'}
        Invoke-BatchControl 'DisconnectAi'
        Invoke-BatchControl 'Approve'
        [void](Find-BatchControl 'ConnectAi')
        if((Test-Path $relay) -or (Test-Path $copilotFile)){throw 'Removal failed'}
        'Batch consent, cancellation, partial failure, retry and removal passed'
    } finally {
        if(!$batch.HasExited){[void]$batch.CloseMainWindow();if(!$batch.WaitForExit(2000)){$batch.Kill()}}
    }
    'Native smoke passed'
} finally {
    Send-MeterEvent 0x1F
    Send-MeterEvent 0x10
    if(!$p.WaitForExit(4000)){throw 'Preview failed to exit'}
}
