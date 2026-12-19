# Windows PowerShell. Profile a separate preview and its tab watcher with synthetic events.
param([string]$OutDir='bin',[ValidateRange(10,240)][int]$Seconds=40,
      [ValidateRange(10,600)][int]$IdleSeconds=120,[ValidateRange(1,10)][int]$Cycles=1,
      [ValidateRange(0,600)][int]$RecoverySeconds=0)
$ErrorActionPreference='Stop'
$dir=(Resolve-Path -LiteralPath "$PSScriptRoot\$OutDir").Path
$helper=Join-Path $dir 'AiMeterWidget.Forms.exe'
function Get-TabHelpers {
    Get-Process -Name AiMeterWidget.Forms -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $helper}
}
if(Get-TabHelpers){throw 'Use a separate build directory without running helpers'}
$work=(New-Item -ItemType Directory -Path "$dir\build\cpu-$([guid]::NewGuid().ToString('N'))").FullName
$env:TMP=$env:TEMP=$work
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class MeterCpu {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr w,out uint id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w,int msg,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr p,int flag);
    [StructLayout(LayoutKind.Sequential)]
    struct CopyData {public IntPtr Kind; public int Bytes; public IntPtr Text;}
    [DllImport("user32.dll",EntryPoint="SendMessageTimeoutW")]
    static extern IntPtr Send(IntPtr w,int msg,IntPtr sender,ref CopyData data,uint flags,uint ms,out IntPtr result);
    public static bool Relay(IntPtr w,string line) {
        var data=new CopyData {Kind=new IntPtr(0x41494D31),Bytes=line.Length*2,Text=Marshal.StringToHGlobalUni(line)};
        IntPtr result;
        try {return Send(w,74,IntPtr.Zero,ref data,2,3000,out result)!=IntPtr.Zero && result!=IntPtr.Zero;}
        finally {Marshal.FreeHGlobal(data.Text);}
    }
}
'@
function Send-TaskEvent($EventName,$Session,$Tab='') {
    $line="$EventName`t$Session`tturn`tDemo`t$([DateTime]::UtcNow.ToFileTimeUtc())"
    if($Tab){$line+="`t$Tab"}
    if(![MeterCpu]::Relay($window,$line)){throw "Rejected $EventName"}
}
function Measure-Stage($Name,$Duration,$Watcher=$null) {
    $process.Refresh()
    $start=$process.TotalProcessorTime.TotalMilliseconds
    if($Watcher){$prior=$Watcher.TotalProcessorTime.TotalMilliseconds}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds $Duration
    $process.Refresh()
    $ms=$process.TotalProcessorTime.TotalMilliseconds-$start
    $elapsed=$clock.Elapsed.TotalSeconds
    $extra=0
    if($Watcher){
        $Watcher.Refresh()
        $extra=$Watcher.TotalProcessorTime.TotalMilliseconds-$prior
    }
    [pscustomobject]@{Cycle=$cycle; Stage=$Name; Seconds=[math]::Round($elapsed,3); CpuMs=$ms
        CpuOneCorePct=[math]::Round($ms/(10*$elapsed),5); TabWatcherMs=$extra; Handles=$process.HandleCount
        Threads=$process.Threads.Count; GDI=[MeterCpu]::GetGuiResources($process.Handle,0)
        USER=[MeterCpu]::GetGuiResources($process.Handle,1); PrivateKiB=$process.PrivateMemorySize64/1KB}
}
if([MeterCpu]::FindWindow('AiMeterNative','AI Meter Widget preview').ToInt64()){throw 'Existing preview'}
$env:LOCALAPPDATA=$work
$process=Start-Process "$dir\AiMeterWidget.exe" -ArgumentList '--preview' -WindowStyle Hidden -PassThru
try {
    [uint32]$owner=0
    for($i=0;$i -lt 100 -and !$process.HasExited;$i++){
        Start-Sleep -Milliseconds 100
        $window=[MeterCpu]::FindWindow('AiMeterNative','AI Meter Widget preview')
        [void][MeterCpu]::GetWindowThreadProcessId($window,[ref]$owner)
        if($owner -eq $process.Id){break}
    }
    if($process.HasExited -or $owner -ne $process.Id){throw 'Preview unavailable'}
    Start-Sleep -Seconds 2
    $cycle=0
    Measure-Stage Idle $IdleSeconds
    for($cycle=1;$cycle -le $Cycles;$cycle++){
        Send-TaskEvent submit "first-$cycle"
        Measure-Stage Running $Seconds
        Send-TaskEvent done "first-$cycle"
        Start-Sleep -Seconds 6
        Measure-Stage Unread $Seconds
        Send-TaskEvent done "second-$cycle" ('u'+[guid]::NewGuid().ToString('N'))
        Start-Sleep -Seconds 6
        $watchers=@(Get-TabHelpers)
        if($watchers.Count -ne 1){throw 'Expected one preview tab watcher'}
        Measure-Stage Stacked $Seconds $watchers[0]
        Send-TaskEvent end "second-$cycle"
        Send-TaskEvent end "first-$cycle"
        if(!$watchers[0].WaitForExit(3000)){throw 'Tab watcher still running'}
        $watchers[0].Dispose()
        Measure-Stage Cleared $Seconds
        for($left=$RecoverySeconds;$left -gt 0;$left-=15){
            Measure-Stage Recovery ([math]::Min($left,15))
        }
    }
} finally {
    if(!$process.HasExited -and $owner -eq $process.Id){[void][MeterCpu]::PostMessage($window,16,0,0)}
    if(!$process.WaitForExit(5000)){throw 'Preview did not exit'}
    $process.Dispose()
}
