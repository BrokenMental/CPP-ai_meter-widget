param([string]$OutDir='bin',[ValidateRange(1,86400)][int]$Seconds=60,
      [ValidateRange(1,10000)][int]$Rounds=300)
$ErrorActionPreference='Stop'
$env:TEMP=$env:TMP=(Resolve-Path "$OutDir\build").Path
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class MeterSoak {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr w,out uint id);
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr process,int flag);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr wp,IntPtr lp,uint flags,uint ms,out IntPtr result);
}
'@
function Send-PreviewEvent([int]$Message,[int]$Key) {
    $result=[IntPtr]::Zero
    if(![MeterSoak]::SendMessageTimeout($window,$Message,$Key,0,2,3000,[ref]$result).ToInt64()){
        throw 'Preview unresponsive'
    }
}
function Get-MeterSample($Stage) {
    $process.Refresh()
    if($process.HasExited){throw 'Preview exited'}
    [pscustomobject]@{
        Stage=$Stage
        Seconds=[math]::Round($clock.Elapsed.TotalSeconds,2)
        CpuMs=$process.TotalProcessorTime.TotalMilliseconds
        PrivateKiB=$process.PrivateMemorySize64/1KB
        WorkingKiB=$process.WorkingSet64/1KB
        Handles=$process.HandleCount
        GDI=[MeterSoak]::GetGuiResources($process.Handle,0)
        USER=[MeterSoak]::GetGuiResources($process.Handle,1)
    }
}
function Invoke-PreviewCycles([int]$Count) {
    for($i=0;$i -lt $Count;$i++){
        Send-PreviewEvent 0x100 77
        Send-PreviewEvent 0x0F 0
        if($i%3 -eq 2){
            Send-PreviewEvent 0x218 4
            Send-PreviewEvent 0x218 18
        }
    }
}
$clock=[Diagnostics.Stopwatch]::StartNew()
$process=Start-Process "$OutDir\AiMeterWidget.exe" -ArgumentList '--preview-long' -WindowStyle Hidden -PassThru
$owned=$false
try {
    Start-Sleep -Seconds 2
    $window=[MeterSoak]::FindWindow('AiMeterNative','AI Meter Widget preview')
    [uint32]$owner=0
    [void][MeterSoak]::GetWindowThreadProcessId($window,[ref]$owner)
    if($owner -ne $process.Id -or $process.HasExited){throw 'Preview unavailable'}
    $owned=$true
    Invoke-PreviewCycles 30
    Start-Sleep -Seconds 2
    $before=Get-MeterSample 'warm'
    Start-Sleep -Seconds $Seconds
    $idle=Get-MeterSample 'idle'
    Invoke-PreviewCycles $Rounds
    $first=Get-MeterSample 'first'
    Invoke-PreviewCycles $Rounds
    Start-Sleep -Seconds 2
    $last=Get-MeterSample 'last'
    @($before,$idle,$first,$last) | Format-Table -AutoSize | Out-String -Width 180
    if(!$last.GDI -or !$last.USER -or $last.GDI-$before.GDI -gt 3 -or
       $last.USER-$before.USER -gt 3 -or $last.Handles-$before.Handles -gt 5){
        throw 'Inspect resource counts'
    }
} finally {
    if($owned -and !$process.HasExited){Send-PreviewEvent 16 0}
    if(!$process.WaitForExit(5000)){throw 'Preview did not exit'}
    $process.Dispose()
}
