# Optional PowerShell profile integration. Install beside AiMeterWidget.Forms.exe.
if ($env:WT_SESSION -and !(Test-Path Function:\codex) -and !(Test-Path Alias:\codex)) {
    function global:codex {
        $cli = Get-Command codex -CommandType ExternalScript,Application -ErrorAction Stop |
            Select-Object -First 1
        if ($MyInvocation.ExpectingInput) {
            $input | & $cli @args
            return
        }
        $helper = Join-Path $PSScriptRoot 'AiMeterWidget.Forms.exe'
        if (($args.Count -and $args[0] -ne 'resume') -or $args -contains '--no-daemon' -or
            !(Test-Path -LiteralPath $helper -PathType Leaf)) {
            & $cli @args
            return
        }
        # Capture before the TUI starts updating the title. Restore the shell on exit.
        $previous = $env:AIMETER_TAB
        try {
            # Use an explicit pipeline so PowerShell waits for the GUI helper's stdout.
            $tab = (& $helper --tab-id | Out-String).Trim()
            if ($tab -cmatch '^u[0-9a-f]{32}$') { $env:AIMETER_TAB = $tab }
            & $cli --no-daemon @args
        } finally {
            $env:AIMETER_TAB = $previous
        }
    }
}
