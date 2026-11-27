[CmdletBinding()]
param([string]$Game)

$ErrorActionPreference = 'Stop'
if (!$Game -and (Test-Path (Join-Path $PSScriptRoot 'mhgu-relink.exe'))) { $Game = $PSScriptRoot }
if (!$Game) {
    Add-Type -AssemblyName System.Windows.Forms
    $picker = [Windows.Forms.FolderBrowserDialog]::new()
    $picker.Description = '请选择含 mhgu-relink.exe 的游戏目录'
    if ($picker.ShowDialog() -ne 'OK') { return }
    $Game = $picker.SelectedPath
}
$Game = (Resolve-Path -LiteralPath $Game).Path
$exe = Join-Path $Game 'mhgu-relink.exe'
if (!(Test-Path -LiteralPath $exe) -or
    (Get-FileHash -LiteralPath $exe).Hash -ne '0EC74E1D1DB8779C1DF8D49D5B92D61DD7E0120EA7B39F1B86699298B16A5CB6') {
    throw '请选择本版支持的 Windows MHGU Relink 0.3.4 游戏目录。'
}
foreach ($process in @(Get-Process -Name mhgu-relink -ErrorAction SilentlyContinue)) {
    if ($process.Path -eq $exe) { throw '请先关闭此目录里的 MHGU Relink。' }
}
$module = 'engine_modules/anime_toon'
$mod = 'mods/Anime_Toon'
foreach ($name in $module, $mod) {
    if (!(Test-Path -LiteralPath (Join-Path $PSScriptRoot $name))) { throw "Missing package folder $name" }
}
$backup = (New-Item -ItemType Directory -Path (Join-Path $Game ('anime_toon_backup_' + (Get-Date -Format 'yyyyMMdd_HHmmss_fff')))).FullName
foreach ($name in $module, $mod, 'engine_modules/enabled.txt', 'mods/load_order.txt') {
    $active = Join-Path $Game $name
    if (Test-Path -LiteralPath $active) {
        $target = Join-Path $backup $name
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        Copy-Item -LiteralPath $active -Destination $target -Recurse
    }
}
foreach ($name in $module, $mod) {
    $dest = (New-Item -ItemType Directory -Force -Path (Join-Path $Game $name)).FullName
    foreach ($item in Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot $name)) {
        if ($item.Name -eq 'anime_toon.ini' -and (Test-Path -LiteralPath (Join-Path $dest $item.Name))) {
            continue
        }
        Copy-Item -LiteralPath $item.FullName -Destination $dest -Recurse -Force
    }
}
function Enable-Entry([string]$Path, [string]$Entry) {
    $bytes = [Text.Encoding]::GetEncoding(28591)
    $text = if (Test-Path -LiteralPath $Path) { $bytes.GetString([IO.File]::ReadAllBytes($Path)) } else { '' }
    $entryPattern = [regex]::Escape($Entry)
    $active = [regex]::new("(?mi)^[ \t]*$entryPattern[ \t]*(?=\r?$)")
    $disabled = [regex]::new("(?mi)^[ \t]*#[ \t]*(?:off:[ \t]*)?$entryPattern[ \t]*(?=\r?$)")
    if ($active.IsMatch($text)) { return }
    if ($disabled.IsMatch($text)) { $text = $disabled.Replace($text, $Entry) }
    else { $text = $text.TrimEnd("`r", "`n") + "`r`n$Entry`r`n" }
    [IO.File]::WriteAllBytes($Path, $bytes.GetBytes($text))
}
Enable-Entry -Path (Join-Path $Game 'engine_modules/enabled.txt') -Entry 'anime_toon'
Enable-Entry -Path (Join-Path $Game 'mods/load_order.txt') -Entry 'Anime_Toon'
Write-Host "已安装 Anime Toon v5.4（Relink）。备份目录 $backup"

