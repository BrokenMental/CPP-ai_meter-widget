# Receives Claude Code statusLine JSON on stdin. Persist only rate limits.
$ErrorActionPreference = 'Stop'
$info = [Console]::In.ReadToEnd() | ConvertFrom-Json
$folder = Join-Path $env:LOCALAPPDATA 'AiMeter'
[void][IO.Directory]::CreateDirectory($folder)
$path = Join-Path $folder 'claude.json'
if ($null -ne $info.rate_limits) {
    $snapshot = @{rate_limits = $info.rate_limits} | ConvertTo-Json -Depth 6 -Compress
    [IO.File]::WriteAllText($path, $snapshot)
    if ($null -ne $info.rate_limits.five_hour.used_percentage) {
        Write-Output ("5h used {0}%" -f $info.rate_limits.five_hour.used_percentage)
    }
} else {
    [IO.File]::WriteAllText($path, '{"rate_limits":{}}')
}
