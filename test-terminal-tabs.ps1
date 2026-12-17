# Run through test-native.ps1 -TerminalTabs inside the click-through preview.
if(!$TerminalTabs -or !$handle){throw 'Run test-native.ps1 -TerminalTabs'}
$root=(New-Item -ItemType Directory (Join-Path $previewDir ([guid]::NewGuid().ToString('N')))).FullName
$helper=(Resolve-Path "$OutDir\AiMeterWidget.Forms.exe").Path
Copy-Item $helper,"$OutDir\codex-terminal.ps1" -Destination $root
foreach($name in 'codex','claude','agy','copilot'){
    '$env:AIMETER_TAB' | Set-Content "$root\$name.ps1" -Encoding Ascii
}
@'
param($Index)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$env:PATH=$PSScriptRoot
$env:AIMETER_TAB=''
$Host.UI.RawUI.WindowTitle='AI Meter test'
Start-Sleep -Milliseconds (700+400*[int]$Index)
. "$PSScriptRoot\codex-terminal.ps1"
@((codex),(codex resume),(claude),(agy),(copilot)) | Set-Content "$Index.txt" -Encoding Ascii
for($i=0;$i -lt 300 -and !(Test-Path done);$i++){Start-Sleep -Milliseconds 150}
'@ | Set-Content "$root\tab.ps1" -Encoding Ascii
try {
    $launch=@('-w','new')
    foreach($index in 1,2,3){
        if($index -gt 1){$launch+=';'}
        $launch+=@('new-tab','-d',$root,'powershell.exe','-NoProfile','-File',"$root\tab.ps1",$index)
    }
    & wt.exe @launch
    $ids=@()
    foreach($index in 1,2,3){
        for($i=0;$i -lt 120 -and !(Test-Path "$root\$index.txt");$i++){Start-Sleep -Milliseconds 150}
        $keys=@(Get-Content "$root\$index.txt")
        if($keys.Count -ne 5 -or ($keys -cnotmatch '^u[0-9a-f]{32}$') -or @($keys | Sort-Object -Unique).Count -ne 1){
            throw "Inconsistent binding in tab $index"
        }
        $ids+=$keys[0]
    }
    if(($ids | Sort-Object -Unique).Count -ne 3){throw 'Tab IDs collided'}
    foreach($provider in '','Claude:','Antigravity:','Copilot:'){
        & $helper --select-tab $ids[2] | Out-Null
        Start-Sleep -Milliseconds 500
        foreach($index in 0,1){
            $key=$provider+"demo-$index"
            $time=[DateTime]::UtcNow.ToFileTimeUtc()
            if(![MeterWindow]::Relay($handle,"submit`t$key`tt1`tDemo`t$time`t$($ids[$index])")){throw 'Submit failed'}
            if(![MeterWindow]::Relay($handle,"done`t$key`tt1`tDemo`t$($time+1)")){throw 'Completion failed'}
        }
        Start-Sleep -Milliseconds 750
        foreach($count in 2,1,0){
            if($count -lt 2){& $helper --select-tab $ids[1-$count] | Out-Null}
            $goal=$emptyPass+(@(0,34,37)[$count]*$scale)
            for($i=0;$i -lt 25 -and [Math]::Abs((Get-MeterHeight)-$goal) -gt 1;$i++){Start-Sleep -Milliseconds 120}
            if([Math]::Abs((Get-MeterHeight)-$goal) -gt 1){throw "Tab check failed $provider $count unread, height $(Get-MeterHeight), expected $goal"}
        }
        foreach($index in 0,1){
            $key=$provider+"demo-$index"
            if(![MeterWindow]::Relay($handle,"end`t$key`t`tDemo`t$([DateTime]::UtcNow.ToFileTimeUtc())")){throw 'End failed'}
        }
    }
    'Three real tabs, four simulated providers, 2 -> 1 -> 0 unread passed'
} finally {New-Item -ItemType File "$root\done" -Force | Out-Null}
