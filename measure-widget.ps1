# Windows PowerShell. Sample the live widget without sending messages or changing power policy.
param([ValidateRange(1,604800)][int]$Seconds=14400,
      [ValidateRange(1,3600)][int]$Interval=30,
      [string]$WidgetPath="$PSScriptRoot\bin\AiMeterWidget.exe")
$ErrorActionPreference='Stop'
$exe=(Resolve-Path -LiteralPath $WidgetPath).ProviderPath
$session=[Diagnostics.Process]::GetCurrentProcess().SessionId
$widgets=@(Get-Process -Name AiMeterWidget | Where-Object {$_.SessionId -eq $session -and $_.Path -eq $exe})
if($widgets.Count -ne 1){throw 'Expected one running widget at the specified path in this session.'}
$widget=$widgets[0]
$run=Join-Path $PSScriptRoot ('bin\measurements\'+(Get-Date -Format yyyyMMdd-HHmmss)+'-'+$PID)
[void](New-Item -ItemType Directory -Path $run)
$csv=Join-Path $run 'samples.csv'
$report=Join-Path $run 'summary.json'
$env:TEMP=$env:TMP=$run
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class LiveMeter {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr process,int flag);
    [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr hwnd);
    [DllImport("kernel32.dll")] static extern bool QueryUnbiasedInterruptTime(out ulong time);
    public static double AwakeSeconds() {
        ulong time;
        if(!QueryUnbiasedInterruptTime(out time)) throw new InvalidOperationException("Cannot read awake time");
        return time / 10000000.0;
    }
}
"@
function Get-WidgetMetrics {
    $widget.Refresh()
    [uint32]$owner=0
    $window=[LiveMeter]::FindWindow('AiMeterNative','AI Meter Widget')
    [void][LiveMeter]::GetWindowThreadProcessId($window,[ref]$owner)
    if($owner -ne $widget.Id){throw 'Widget window changed or inaccessible'}
    $now=[DateTimeOffset]::Now
    $elapsed=[LiveMeter]::AwakeSeconds()-$origin
    $cpu=$widget.TotalProcessorTime.TotalMilliseconds
    $cpuPercent=$null
    if($previous -and $elapsed -gt $previous.AwakeSeconds){
        $cpuPercent=[math]::Round(($cpu-$previous.CpuMs)/(10*($elapsed-$previous.AwakeSeconds)),5)
    }
    $helpers=0
    $helperBytes=0L
    foreach($helper in [Diagnostics.Process]::GetProcessesByName('AiMeterWidget.Forms')){
        try {
            if($helper.SessionId -eq $session -and !$helper.HasExited){
                $helperBytes+=$helper.PrivateMemorySize64
                $helpers++
            }
        } catch [InvalidOperationException] {} finally {$helper.Dispose()}
    }
    [pscustomobject][ordered]@{
        Time=$now.ToString('o')
        Pid=$widget.Id
        AwakeSeconds=[math]::Round($elapsed,3)
        WallSeconds=[math]::Round(($now-$start).TotalSeconds,3)
        CpuMs=$cpu
        CpuOneCorePct=$cpuPercent
        PrivateKiB=$widget.PrivateMemorySize64/1KB
        WorkingKiB=$widget.WorkingSet64/1KB
        Handles=$widget.HandleCount
        GDI=[LiveMeter]::GetGuiResources($widget.Handle,0)
        USER=[LiveMeter]::GetGuiResources($widget.Handle,1)
        Hung=[LiveMeter]::IsHungAppWindow($window)
        Helpers=$helpers
        HelperPrivateKiB=$helperBytes/1KB
    }
}
function Write-MeasurementSummary([string]$State) {
    $duration=$previous.AwakeSeconds-$first.AwakeSeconds
    $stats=[ordered]@{
        State=$State
        Pid=$first.Pid
        Started=$first.Time
        Latest=$previous.Time
        TargetSeconds=$Seconds
        IntervalSeconds=$Interval
        Samples=$count
        AwakeSeconds=$previous.AwakeSeconds
        WallSeconds=$previous.WallSeconds
        MaxGapSeconds=[math]::Round($maxGap,3)
        HungSamples=$hung
        CpuOneCorePct=if($duration -gt 0){[math]::Round(($previous.CpuMs-$first.CpuMs)/(10*$duration),5)}else{$null}
    }
    foreach($key in $keys){
        $stats[$key]=[ordered]@{First=$first.$key;Minimum=$mins[$key];Maximum=$maxs[$key];Latest=$previous.$key}
    }
    $tmp="$report.tmp"
    [IO.File]::WriteAllText($tmp,($stats | ConvertTo-Json -Depth 4),[Text.UTF8Encoding]::new($false))
    if([IO.File]::Exists($report)){[IO.File]::Replace($tmp,$report,[NullString]::Value)}
    else {[IO.File]::Move($tmp,$report)}
}
$keys='PrivateKiB','WorkingKiB','Handles','GDI','USER','Helpers','HelperPrivateKiB'
$mins=@{}
$maxs=@{}
$first=$previous=$null
$count=$hung=0
$maxGap=0.0
$start=[DateTimeOffset]::Now
$origin=[LiveMeter]::AwakeSeconds()
$state='Interrupted'
"Output: $run"
try {
    while($true){
        if($widget.HasExited){$state='WidgetExited';break}
        try {$sample=Get-WidgetMetrics}
        catch {if($widget.HasExited){$state='WidgetExited';break};throw}
        if(!$count){$first=$sample}
        else {$maxGap=[math]::Max($maxGap,($sample.AwakeSeconds-$previous.AwakeSeconds))}
        foreach($key in $keys){
            if(!$count -or $sample.$key -lt $mins[$key]){$mins[$key]=$sample.$key}
            if(!$count -or $sample.$key -gt $maxs[$key]){$maxs[$key]=$sample.$key}
        }
        if($sample.Hung){$hung++}
        $sample | Export-Csv -LiteralPath $csv -NoTypeInformation -Encoding UTF8 -Append:($count -gt 0)
        $count++
        $previous=$sample
        $elapsed=[LiveMeter]::AwakeSeconds()-$origin
        if($sample.AwakeSeconds -ge $Seconds){$state='Completed';break}
        if($elapsed -ge $Seconds){continue}
        Write-MeasurementSummary 'Running'
        $next=[math]::Min([double]$Seconds,([math]::Floor($elapsed/$Interval)+1)*$Interval)
        $wait=$next-([LiveMeter]::AwakeSeconds()-$origin)
        if($wait -gt 0){[Threading.Thread]::Sleep([int][math]::Ceiling(1000*$wait))}
    }
} finally {
    $widget.Dispose()
    if($count){Write-MeasurementSummary $state}
}
Get-Content -LiteralPath $report -Raw
