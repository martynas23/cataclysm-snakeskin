# Adds file names and line numbers to a crash or freeze log.
#
#   tools\crashlog.ps1                      # the newest log in crashlogs\
#   tools\crashlog.ps1 crashlogs\crash-2026-12-27-200000.txt
#   tools\crashlog.ps1 <log> -Exe snakeskin_dev.exe
#
# Needs the same build of the exe that wrote the log ("Build xxxxxxxx" in it).
param([string]$Log = "", [string]$Exe = "snakeskin.exe")
$root = Split-Path -Parent $PSScriptRoot
if (-not $Log) {
  $newest = Get-ChildItem "$root\crashlogs\*.txt" -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime | Select-Object -Last 1
  if (-not $newest) { Write-Output "No logs in crashlogs."; exit 1 }
  $Log = $newest.FullName
}
if (-not (Test-Path $Exe)) { $Exe = Join-Path $root $Exe }
$text = Get-Content $Log
$text
$bytes = New-Object byte[] 4096
$fs = [IO.File]::Open((Resolve-Path $Exe), 'Open', 'Read', 'ReadWrite')
[void]$fs.Read($bytes, 0, 4096); $fs.Close()
$stamp = '{0:x8}' -f [BitConverter]::ToUInt32($bytes, [BitConverter]::ToInt32($bytes, 60) + 8)
if (-not ($text -match "^Build $stamp")) {
  Write-Output "`n$Exe is build $stamp, not the one that wrote this log: no line numbers."
  exit 1
}
$env:PATH = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;$env:PATH"
$addresses = $text | Select-String '^  @([0-9a-f]+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value }
Write-Output "`nFiles and lines:"
if ($addresses) { addr2line -e $Exe -f -C -i -p $addresses }
