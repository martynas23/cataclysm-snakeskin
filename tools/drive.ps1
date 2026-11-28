param([string]$Keys = "", [string]$Out = "", [switch]$Launch, [int]$Wait = 3, [int]$Gap = 250, [string]$GameArgs = "")
Add-Type -AssemblyName System.Drawing
if (-not ("DW" -as [type])) {
Add-Type @'
using System; using System.Runtime.InteropServices;
public class DW { [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
[DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
public struct RECT { public int L,T,R,B; } }
'@
}
$exe = "C:\Users\disco\Desktop\Deadwater\snakeskin.exe"
if ($Launch) {
  Get-Process snakeskin -ErrorAction SilentlyContinue | Stop-Process -Force
  if ($GameArgs) { Start-Process $exe -ArgumentList $GameArgs -WorkingDirectory "C:\Users\disco\Desktop\Deadwater" | Out-Null }
  else { Start-Process $exe -WorkingDirectory "C:\Users\disco\Desktop\Deadwater" | Out-Null }
  Start-Sleep 4
}
$p = Get-Process snakeskin -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $p) { "NOT RUNNING"; exit 1 }
$h = $p.MainWindowHandle
# {N} in Keys = wait N seconds; ~ = Enter
$i = 0
while ($i -lt $Keys.Length) {
  $c = $Keys[$i]
  if ($c -eq '{') { $j = $Keys.IndexOf('}', $i); Start-Sleep ([int]$Keys.Substring($i+1, $j-$i-1)); $i = $j + 1; continue }
  $code = [int]$c; if ($c -eq '~') { $code = 13 }
  [DW]::PostMessage($h, 0x0102, [IntPtr]$code, [IntPtr]1) | Out-Null
  Start-Sleep -Milliseconds $Gap
  $i++
}
Start-Sleep $Wait
$p.Refresh(); if ($p.HasExited) { "EXITED code=$($p.ExitCode)"; exit 1 }
if ($Out) {
  $r = New-Object DW+RECT; [DW]::GetWindowRect($h, [ref]$r) | Out-Null
  $bmp = New-Object System.Drawing.Bitmap ($r.R-$r.L), ($r.B-$r.T)
  $g = [System.Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc(); [DW]::PrintWindow($h, $dc, 2) | Out-Null; $g.ReleaseHdc($dc)
  $bmp.Save($Out); "saved $Out"
}
