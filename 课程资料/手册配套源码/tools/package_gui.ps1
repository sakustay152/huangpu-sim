# 打包 Windows GUI、运行数据、贴图和音乐。存档留在玩家的游戏目录中。
param(
    [string]$Executable = 'build-rel/huangpu_gui.exe',
    [string]$Output = 'huangpu-sim-v1.3.0-gui-full-win64.zip'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (![IO.Path]::IsPathRooted($Executable)) { $Executable = Join-Path $repo $Executable }
if (![IO.Path]::IsPathRooted($Output)) { $Output = Join-Path $repo $Output }
$exe = Get-Item -LiteralPath $Executable
if ($exe.PSIsContainer) { throw "请选择已经编译的 huangpu_gui.exe" }

$dataDirectory = Get-Item -LiteralPath (Join-Path $repo 'data')
$instructions = Get-Item -LiteralPath (Join-Path $PSScriptRoot 'release-notes/使用说明-GUI.txt')
$files = Get-ChildItem -LiteralPath $dataDirectory.FullName -Recurse -File
$temporary = Join-Path (Split-Path -Parent $Output) ('.huangpu-' + [guid]::NewGuid() + '.zip')
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
try {
    $archive = [IO.Compression.ZipFile]::Open($temporary, [IO.Compression.ZipArchiveMode]::Create)
    try {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $exe.FullName, 'huangpu_gui.exe') | Out-Null
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $instructions.FullName, $instructions.Name) | Out-Null
        foreach ($file in $files) {
            $relative = $file.FullName.Substring($dataDirectory.FullName.Length + 1).Replace('\', '/')
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, "data/$relative") | Out-Null
        }
    } finally {
        $archive.Dispose()
    }
    Move-Item -LiteralPath $temporary -Destination $Output -Force
} finally {
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary }
}
Get-Item -LiteralPath $Output
