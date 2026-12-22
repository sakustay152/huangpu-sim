# tools/gui_screenshot.ps1 - stock system v1.2.3 verification shots
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class W {
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    public struct RECT { public int L, T, R, B; }
}
'@
[void][W]::SetProcessDPIAware()

$script:hwnd = [IntPtr]::Zero

function Shot([string]$path) {
    $r = New-Object W+RECT
    [void][W]::GetWindowRect($script:hwnd, [ref]$r)
    $w = $r.R - $r.L; $ht = $r.B - $r.T
    $bmp = New-Object System.Drawing.Bitmap($w, $ht)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Write-Host "SHOT $path"
}

function Click([int]$cx, [int]$cy) {
    $lp = [IntPtr](($cy -shl 16) -bor ($cx -band 0xFFFF))
    [void][W]::PostMessageW($script:hwnd, 0x0201, [IntPtr]1, $lp)
    Start-Sleep -Milliseconds 400
}

$p = Start-Process -FilePath '.\huangpu_gui.exe' -PassThru
Start-Sleep -Milliseconds 1800
$p.Refresh()
if ($p.HasExited) { throw 'app exited' }
$script:hwnd = $p.MainWindowHandle
if ($script:hwnd -eq [IntPtr]::Zero) { throw 'no main window' }

# title -> load slot 3 (week 2, ~8 bars)
Click 500 430
Start-Sleep -Milliseconds 300
Shot 'shot_saveload.png'
Click 500 308          # slot 3
Start-Sleep -Milliseconds 600
# campus -> stock screen
Click 742 515          # row2 col5
Start-Sleep -Milliseconds 500
Shot 'shot_stock.png'
# buy 1000 (no confirm for small) -> stock with position + avg line
Click 262 515          # row2 col2? that is 学股市知识... buy1000 is row1 col2 (262,513)
Stop-Process -Id $p.Id -Force
Write-Host 'DONE'
