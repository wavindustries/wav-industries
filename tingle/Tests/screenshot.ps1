# Opens the standalone app, presses Random ASMR and saves pictures before and after.
param([string]$App, [string]$Out)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rt, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int c, uint f);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, UIntPtr e);
}
"@
function Shot($name) {
  $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $bmp.Save("$Out\$name.png")
}
New-Item -ItemType Directory -Force $Out | Out-Null
try { Set-DisplayResolution -Width 1920 -Height 1080 -Force } catch { Write-Host "Kept the default resolution" }
$p = Start-Process $App -PassThru
Start-Sleep 10
$p.Refresh()
$h = $p.MainWindowHandle
[Win]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 1) | Out-Null
[Win]::SetForegroundWindow($h) | Out-Null
Start-Sleep 2
Shot "1-open"
$r = New-Object Win+R
[Win]::GetWindowRect($h, [ref]$r) | Out-Null
Write-Host "Window $($r.L),$($r.T) to $($r.Rt),$($r.B)"
[Win]::SetCursorPos($r.L + 101, $r.T + 413) | Out-Null
Start-Sleep -Milliseconds 500
[Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 80; [Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
Start-Sleep 20
Shot "2-random"
Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | Select-Object ProcessId, ParentProcessId | Format-Table | Out-String | Write-Host
Write-Host "Tingle is process $($p.Id), still running: $(-not $p.HasExited)"
Stop-Process -Id $p.Id
