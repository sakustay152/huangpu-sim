# tools/gui_screenshot.ps1 - launch GUI, drive with PostMessage, capture screenshots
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

Shot 'shot_title.png'
# ---- new game: title button 1 center (500, 366)
Click 500 366
Start-Sleep -Milliseconds 500
Shot 'shot_event.png'
# ---- pick event choice 1 (500, 316) then Enter to close
Click 500 316
Key 13
Start-Sleep -Milliseconds 400
Shot 'shot_campus.png'
# ---- achievements: row2 col6 center (902, 393)
Click 902 393
Start-Sleep -Milliseconds 500
Shot 'shot_ach_locked.png'
# ---- back (108, 668) then back to title (176+74=? use button row3 col2: (28+160+74, 474+23)) -> click (262, 497)
Click 108 668
Start-Sleep -Milliseconds 300
Click 262 451
Start-Sleep -Milliseconds 400
# ---- load slot 3 from title: button 2 center (500, 430)
Click 500 430
Start-Sleep -Milliseconds 400
Shot 'shot_saveload.png'
# ---- slot 3 (third button) center (500, 308)
Click 500 308
Start-Sleep -Milliseconds 600
Shot 'shot_loaded_campus.png'
# ---- achievements again (902, 393)
Click 902 393
Start-Sleep -Milliseconds 500
Shot 'shot_ach_unlocked.png'
# ---- back, then stock screen (row2 col5 center (742, 393))
Click 108 668
Start-Sleep -Milliseconds 300
Click 742 393
Start-Sleep -Milliseconds 500
Shot 'shot_stock.png'
# ---- back from stock: its return button is row2 col4 center (582, 571); then campus market (row1 col2 center (262, 335))
Click 582 571
Start-Sleep -Milliseconds 300
Click 262 335
Start-Sleep -Milliseconds 500
Shot 'shot_market.png'
Stop-Process -Id $p.Id -Force
Write-Host 'DONE'
