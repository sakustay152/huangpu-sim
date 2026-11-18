# tools/package_gui.ps1 - local zip for the GUI full edition (no upload)
$ErrorActionPreference = 'Stop'
$root = 'D:\面向对象程序设计\HuangpuSim'
$stage = Join-Path $root 'build-rel\stage_gui'
$zipPath = Join-Path $root 'huangpu-sim-v1.2.1-gui-full-win64.zip'

if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Path $stage | Out-Null
New-Item -ItemType Directory -Path (Join-Path $stage 'data') | Out-Null

Copy-Item -LiteralPath (Join-Path $root 'build-rel\huangpu_gui.exe') -Destination $stage
foreach ($json in (Get-ChildItem -LiteralPath (Join-Path $root 'data') -Filter *.json)) {
    Copy-Item -LiteralPath $json.FullName -Destination (Join-Path $stage 'data')
}
Copy-Item -LiteralPath (Join-Path $root 'tools\release-notes\使用说明-GUI.txt') -Destination $stage

if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zipPath)
Remove-Item -LiteralPath $stage -Recurse -Force
$z = Get-Item -LiteralPath $zipPath
Write-Host ('ZIP-OK: ' + $z.Name + '  ' + [math]::Round($z.Length / 1KB) + ' KB')
