# Scripted test run: no visible window, keys fed straight into the game,
# screenshots / screen text / map dumps written by the game itself.
#
#   tools\run.ps1 -New -Seed 1 -Keys 'ZZ{shot:harbor}'
#   tools\run.ps1 -Load Monopen -Keys 'P{shot:port}{esc}' -Out testout\port
#   tools\run.ps1 -Test -New -Keys 'Dicrate of food~i{text:inv}'
#   tools\run.ps1 -Build ...       # rebuild snakeskin.exe first
#
# Key syntax (catacurse.cpp, script_add_keys): plain characters; ~ = Enter;
# {esc} {tab} {bs} {enter} {up} {down} {left} {right} {lb} {tilde};
# {shot:name} -> <out>\name.png, {text:name} -> <out>\name.txt (text grid),
# {map:name} -> <out>\name.txt (whole loaded local map, sight ignored),
# {note:words} -> log.txt.  The run ends when the keys run out and writes
# <out>\final.png, final.txt and log.txt (game state, messages, popups).
# Scripted runs never delete a save on death; nothing is saved unless the
# keys save (S y).
param(
  [string]$Keys = "",
  [string]$Script = "",
  [string]$Load = "",
  [switch]$New,
  [switch]$Test,
  [int]$Seed = -1,
  [string]$Set = "",               # world settings: "size=450,land=30"
  [string]$Out = "testout\run",
  [switch]$Show,
  [switch]$Build,
  [int]$Timeout = 120,
  [string]$Exe = "snakeskin.exe"   # snakeskin_dev.exe when the real game is open
)
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
if ($Build) {
  $env:PATH = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;$env:PATH"
  Get-Process snakeskin -ErrorAction SilentlyContinue | Stop-Process -Force
  $errs = mingw32-make -f Makefile.Windows -j8 CXX=g++ OTHERS=-O2 snakeskin.exe 2>&1 | Select-String "error"
  if ($errs) { $errs | Select-Object -First 30; exit 1 }
}
function Quote([string]$s) { '"' + ($s -replace '"', '\"') + '"' }
$argv = @()
if ($Test) { $argv += "--test" }
if ($New) { $argv += "--new" }
if ($Seed -ge 0) { $argv += "--seed"; $argv += "$Seed" }
if ($Set) { $argv += "--set"; $argv += (Quote $Set) }
if ($Load) { $argv += "--load"; $argv += (Quote $Load) }
if ($Script) { $argv += "--script"; $argv += (Quote $Script) }
if ($Keys -or (-not $Script -and -not $Load -and -not $New)) { $argv += "--keys"; $argv += (Quote $Keys) }
if ($Show) { $argv += "--show" }
$argv += "--out"; $argv += (Quote $Out)
if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
$p = Start-Process ".\$Exe" -ArgumentList ($argv -join ' ') -PassThru
if (-not $p.WaitForExit($Timeout * 1000)) {
  $p.Kill()
  Write-Output "TIMED OUT after $Timeout s (a screen waiting on input that never came?)"
}
if (Test-Path "$Out\log.txt") { Get-Content "$Out\log.txt" }
Get-ChildItem $Out -ErrorAction SilentlyContinue | ForEach-Object { "  $($_.FullName)" }
