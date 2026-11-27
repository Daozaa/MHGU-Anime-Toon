[CmdletBinding()]
param([string]$Game)

$ErrorActionPreference = 'Stop'
if (!$Game -and (Test-Path (Join-Path $PSScriptRoot 'mhgurecomp.exe'))) { $Game = $PSScriptRoot }
if (!$Game) {
    Add-Type -AssemblyName System.Windows.Forms
    $picker = [Windows.Forms.FolderBrowserDialog]::new()
    $picker.Description = 'Select the folder that contains mhgurecomp.exe'
    if ($picker.ShowDialog() -ne 'OK') { return }
    $Game = $picker.SelectedPath
}
$Game = (Resolve-Path -LiteralPath $Game).Path
$exe = Join-Path $Game 'mhgurecomp.exe'
if (!(Test-Path -LiteralPath $exe) -or
    (Get-FileHash -LiteralPath $exe).Hash -ne 'A9DCAA1215E3874AA0C7D3137E4A6916F6F149321033BC27E90449C0210B83DD') {
    throw 'Select the supported Windows MHGU Recomp 0.17.9 folder.'
}
$installedDll = Join-Path $Game 'engine_modules\anime_toon\anime_toon.dll'
foreach ($process in @(Get-Process -Name mhgurecomp -ErrorAction SilentlyContinue)) {
    if ($process.Modules | Where-Object FileName -eq $installedDll) {
        throw 'Close the game instance using this Anime Toon installation.'
    }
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
    Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot $name) | Copy-Item -Destination $dest -Recurse -Force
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
Write-Host "Anime Toon v5.3 installed. Backup: $backup"

