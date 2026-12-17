# Optional Windows Terminal integration. Install beside AiMeterWidget.Forms.exe.
if ($env:WT_SESSION) {
    & {
        $launch = {
            $name = $MyInvocation.MyCommand.Name
            $cli = Get-Command $name -CommandType ExternalScript,Application -ErrorAction Stop |
                Select-Object -First 1
            if ($MyInvocation.ExpectingInput) {
                $input | & $cli @args
                return
            }
            $helper = Join-Path $PSScriptRoot 'AiMeterWidget.Forms.exe'
            $resume = $args.Count -and (($name -eq 'codex' -and $args[0] -ceq 'resume') -or
                ($name -ne 'codex' -and $args[0] -cin '--resume','--continue'))
            if (($args.Count -and !$resume) -or $args -contains '--no-daemon' -or
                !(Test-Path -LiteralPath $helper -PathType Leaf)) {
                & $cli @args
                return
            }
            # Resolve before the TUI changes the title. Never inherit a stale parent tab.
            $previous = $env:AIMETER_TAB
            try {
                $env:AIMETER_TAB = $null
                try {
                    $tab = (& $helper --tab-id | Out-String).Trim()
                    if ($tab -cmatch '^u[0-9a-f]{32}$') { $env:AIMETER_TAB = $tab }
                } catch { Write-Verbose 'AI Meter could not identify this tab.' }
                if ($name -eq 'codex') { & $cli --no-daemon @args }
                else { & $cli @args }
            } finally {
                $env:AIMETER_TAB = $previous
            }
        }
        foreach ($name in 'codex','agy','claude','copilot') {
            if (!(Test-Path "Function:\$name") -and !(Test-Path "Alias:\$name") -and
                (Get-Command $name -CommandType ExternalScript,Application -ErrorAction SilentlyContinue)) {
                Set-Item -Path "Function:\global:$name" -Value $launch
            }
        }
    }
}
