# tools/gui_screenshot.ps1 - location backdrop & BGM verification shots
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
    [void][W]::PostMessageW($script:hwnd, 0x0201, [IntPtr]1, $lp)  # WM_LBUTTONDOWN
    Start-Sleep -Milliseconds 400
}

function Key([int]$vk) {
    [void][W]::PostMessageW($script:hwnd, 0x0100, [IntPtr]$vk, [IntPtr]0)  # WM_KEYDOWN
    Start-Sleep -Milliseconds 300
}

$p = Start-Process -FilePath '.\huangpu_gui.exe' -PassThru
Start-Sleep -Milliseconds 1800
$p.Refresh()
if ($p.HasExited) { throw 'app exited' }
$script:hwnd = $p.MainWindowHandle
if ($script:hwnd -eq [IntPtr]::Zero) { throw 'no main window' }

# title -> new game -> event choice -> campus (dorm)
Click 500 366
Click 500 316
Key 13
Start-Sleep -Milliseconds 500
Shot 'shot_loc_dorm.png'
# move -> travel screen (backdrop strip) -> library
Click 102 457
Start-Sleep -Milliseconds 400
Shot 'shot_travel.png'
Click 500 365          # row4 = library
Start-Sleep -Milliseconds 400
Shot 'shot_loc_library.png'
# move again -> westgate
Click 102 457
Click 500 419          # row5 = westgate
Start-Sleep -Milliseconds 400
Shot 'shot_loc_westgate.png'
# stock screen keeps its own tension theme (track switch visible in log)
Click 742 515
Start-Sleep -Milliseconds 400
Shot 'shot_stock.png'
Stop-Process -Id $p.Id -Force
Write-Host 'DONE'
