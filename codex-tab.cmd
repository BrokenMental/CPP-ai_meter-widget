@echo off
setlocal
rem Keep the calling project's directory and give only the new tab its own ID.
powershell.exe -NoProfile -Command ^
  "$tab = [guid]::NewGuid().ToString('N').Substring(0,12);" ^
  "$launch = '$env:AIMETER_TAB = ''' + $tab + '''' + [Environment]::NewLine + 'codex.cmd --no-daemon';" ^
  "$encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($launch));" ^
  "wt.exe -w 0 new-tab -d $PWD.Path --title ('Codex-' + $tab) --suppressApplicationTitle powershell.exe -NoProfile -EncodedCommand $encoded"
