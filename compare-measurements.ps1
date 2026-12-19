# Read a completed measure-widget.ps1 run. Never mix sessions or overlap the end windows.
param([Parameter(Mandatory)][string]$RunDir)
$ErrorActionPreference='Stop'
$summary=Get-Content -LiteralPath (Join-Path $RunDir 'summary.json') -Raw | ConvertFrom-Json
$rows=@(Import-Csv -LiteralPath (Join-Path $RunDir 'samples.csv') -Encoding UTF8)
if($summary.State -ne 'Completed'){throw "Measurement is $($summary.State)"}
if($rows.Count -lt 2 -or $rows.Count -ne $summary.Samples -or
   $rows[0].Time -ne $summary.Started -or $rows[-1].Time -ne $summary.Latest -or
   [double]$rows[-1].AwakeSeconds -lt $summary.TargetSeconds){throw 'Incomplete or inconsistent samples'}
$previous=$null
$gap=0.0
$hung=0
foreach($row in $rows){
    if([int]$row.Pid -ne $summary.Pid){throw 'Unexpected widget PID'}
    if($previous){
        $elapsed=[double]$row.AwakeSeconds-[double]$previous.AwakeSeconds
        if($elapsed -le 0 -or [double]$row.CpuMs -lt [double]$previous.CpuMs){throw 'Invalid counter order'}
        $gap=[math]::Max($elapsed,$gap)
    }
    if($row.Hung -eq 'True'){$hung++}
    $previous=$row
}
function Get-WindowStats($Samples){
    $seconds=[double]$Samples[-1].AwakeSeconds-[double]$Samples[0].AwakeSeconds
    $result=[ordered]@{
        Samples=$Samples.Count
        From=$Samples[0].Time
        To=$Samples[-1].Time
        CpuOneCorePct=if($seconds -gt 0){
            [math]::Round(([double]$Samples[-1].CpuMs-[double]$Samples[0].CpuMs)/(10*$seconds),5)
        }
    }
    foreach($field in 'PrivateKiB','WorkingKiB','Handles','GDI','USER','Helpers','HelperPrivateKiB'){
        $values=@(foreach($sample in $Samples){[double]$sample.$field})
        $stats=$values | Measure-Object -Average -Minimum -Maximum
        $result[$field]=[ordered]@{
            First=$values[0]; Minimum=$stats.Minimum; Average=[math]::Round($stats.Average,2)
            Maximum=$stats.Maximum; Latest=$values[-1]
        }
    }
    $result
}
$all=Get-WindowStats $rows
if($hung -ne $summary.HungSamples -or [math]::Round($gap,3) -ne $summary.MaxGapSeconds -or
   $all.CpuOneCorePct -ne $summary.CpuOneCorePct){throw 'Summary mismatch'}
foreach($field in 'PrivateKiB','WorkingKiB','Handles','GDI','USER','Helpers','HelperPrivateKiB'){
    foreach($key in 'First','Minimum','Maximum','Latest'){
        if($all[$field][$key] -ne $summary.$field.$key){throw "Summary mismatch for $field $key"}
    }
}
$start=[double]$rows[0].AwakeSeconds
$end=[double]$rows[-1].AwakeSeconds
$result=[ordered]@{Pid=$summary.Pid; HungSamples=$hung; MaxGapSeconds=$summary.MaxGapSeconds; All=$all}
if($end-$start -ge 3600){
    $first=@($rows | Where-Object {[double]$_.AwakeSeconds -lt $start+1800})
    $last=@($rows | Where-Object {[double]$_.AwakeSeconds -gt $end-1800})
    if($first.Count -ge 2 -and $last.Count -ge 2){
        $result.First30Minutes=Get-WindowStats $first
        $result.Last30Minutes=Get-WindowStats $last
    }
}
$result | ConvertTo-Json -Depth 5
