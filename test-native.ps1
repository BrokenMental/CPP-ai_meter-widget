param([string]$OutDir='bin')
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
Add-Type -AssemblyName System.Drawing,UIAutomationClient
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class MeterWindow {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
 [DllImport("user32.dll")] public static extern uint GetMenuItemID(IntPtr menu,int pos);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w,int msg,IntPtr a,IntPtr b);
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr w,int msg,IntPtr a,IntPtr b);
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr w,out System.Drawing.Rectangle rect);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr w);
 [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr w);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr w,IntPtr dc,uint flags);
}
'@ -ReferencedAssemblies System.Drawing
function Send-MeterEvent([int]$Message,[int]$Code=0,[int]$Value=0) {
    [void][MeterWindow]::SendMessage($handle,$Message,[IntPtr]$Code,[IntPtr]$Value)
}
function Save-MeterPreview([string]$Name) {
    $rect=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$rect)
    $image=[Drawing.Bitmap]::new($rect.Width,$rect.Height,[Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $graphics=[Drawing.Graphics]::FromImage($image)
    $dc=$graphics.GetHdc()
    try {if(![MeterWindow]::PrintWindow($handle,$dc,3)){throw 'PrintWindow failed'}}
    finally {$graphics.ReleaseHdc($dc);$graphics.Dispose()}
    $image.Save("$PWD\$OutDir\$Name.png",[Drawing.Imaging.ImageFormat]::Png)
    $bg=$image.GetPixel(10,10)
    $image.Dispose()
    if($bg.R -eq 0){throw 'Empty preview image'}
    return $rect.Width
}
if([MeterWindow]::FindWindow('AiMeterNative','AI Meter preview') -ne [IntPtr]::Zero){throw 'Preview already running'}
$p=Start-Process ".\$OutDir\AiMeter.exe" -ArgumentList '--preview' -PassThru
for($i=0;$i -lt 60;$i++){
    Start-Sleep -Milliseconds 100
    $handle=[MeterWindow]::FindWindow('AiMeterNative','AI Meter preview')
    if($handle -ne [IntPtr]::Zero -or $p.HasExited){break}
}
if($handle -eq [IntPtr]::Zero){throw "Preview not found. Exit code $($p.ExitCode)"}
try {
    $full=Save-MeterPreview 'native-full'
    # Open the first card's interval menu without moving the user's pointer.
    $x=[int](88*$full/316)
    $y=[int](62*$full/316)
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
    Send-MeterEvent 0x111 3
    if([MeterWindow]::IsWindowVisible($handle)){throw 'Hide'}
    Send-MeterEvent 0x8001 0 0x202
    if(![MeterWindow]::IsWindowVisible($handle)){throw 'Restore'}
    Send-MeterEvent 0x111 1
    Start-Sleep -Milliseconds 1800
    $child=Get-CimInstance Win32_Process -Filter ("ParentProcessId="+$p.Id+" AND Name='AiMeter.Forms.exe'")
    if(!$child){throw 'Settings not running'}
    $parent=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
    $cond=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ProcessIdProperty,[int]$child.ProcessId)
    $scope=[System.Windows.Automation.TreeScope]::Descendants
    $window=$parent.FindFirst($scope,$cond)
    if(!$window){$window=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children,$cond)}
    if(!$window){throw 'Settings UI'}
    $item=$window.FindFirst($scope,[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::NameProperty,'Antigravity'))
    $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle()
    $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close()
    Start-Sleep -Milliseconds 700
    if(![MeterWindow]::IsWindowEnabled($handle)){throw 'Owner not enabled'}
    $rect=[Drawing.Rectangle]::Empty
    [void][MeterWindow]::GetClientRect($handle,[ref]$rect)
    if($rect.Height -ge $mini){throw 'Settings did not reach widget'}
    'Native smoke passed'
} finally {
    Send-MeterEvent 0x1F
    Send-MeterEvent 0x10
    if(!$p.WaitForExit(4000)){throw 'Preview failed to exit'}
}
