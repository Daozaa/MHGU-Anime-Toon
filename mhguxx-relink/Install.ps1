# Windows PowerShell 5.1 or PowerShell 7. Run from the extracted package.
param([string]$GameDir)
$ErrorActionPreference = 'Stop'
if (-not $GameDir) {
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'mhguxx-relink.exe')) {
        $GameDir = $PSScriptRoot
    } else {
        Add-Type -AssemblyName System.Windows.Forms
        $picker = New-Object System.Windows.Forms.FolderBrowserDialog
        $picker.Description = 'Select the folder containing mhguxx-relink.exe'
        if ($picker.ShowDialog() -ne 'OK') {return}
        $GameDir = $picker.SelectedPath
    }
}
$GameDir = (Resolve-Path -LiteralPath $GameDir).Path
$exe = Join-Path $GameDir 'mhguxx-relink.exe'
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {throw 'mhguxx-relink.exe not found.'}
if (Get-Process -Name 'mhguxx-relink' -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $exe}) {
    throw 'Close MHGUXX-Relink and try again.'
}
$src = Join-Path $PSScriptRoot 'runtime_mods\anime-toon'
if (-not (Test-Path -LiteralPath (Join-Path $src 'anime_toon.dll'))) {throw 'Extract the full zip first.'}
$runtime = Join-Path $GameDir 'runtime_mods'
$dest = Join-Path $runtime 'anime-toon'
$list = Join-Path $runtime 'enabled.txt'
$utf8 = New-Object System.Text.UTF8Encoding($false,$true)
$before = if (Test-Path -LiteralPath $list) {[IO.File]::ReadAllText($list,$utf8)} else {''}
$after = $before
if ($before -cnotmatch '(?m)^[ \t]*anime-toon[ \t]*(?:[#;].*)?\r?$') {
    if ($after.Length -and -not $after.EndsWith([char]10)) { $after += [Environment]::NewLine }
    $after += 'anime-toon' + [Environment]::NewLine
}
[IO.Directory]::CreateDirectory((Join-Path $dest 'defaults')) | Out-Null
if ((Resolve-Path -LiteralPath $src).Path -ne (Resolve-Path -LiteralPath $dest).Path) {
    $files = @('mod.ini','anime_toon.dll','defaults\settings.bin','defaults\profiles.bin','defaults\atmosphere.bin','defaults\shadow_lights.bin','defaults\hunter_light.bin','defaults\bloom.bin','defaults\ramp.txt')
    if (Test-Path -LiteralPath (Join-Path $src 'libanime_toon.so') -PathType Leaf) { $files += 'libanime_toon.so' }
    foreach ($rel in $files) {
        $to = Join-Path $dest $rel
        if ($rel -eq 'defaults\ramp.txt' -and (Test-Path -LiteralPath $to)) {continue}
        Copy-Item -LiteralPath (Join-Path $src $rel) -Destination $to -Force
    }
}
if ($after -ne $before) {
    $temp = Join-Path $runtime ([IO.Path]::GetRandomFileName())
    [IO.File]::WriteAllText($temp,$after,$utf8)
    if (Test-Path -LiteralPath $list) {
        [IO.File]::Replace($temp,$list,($list+'.'+[DateTime]::UtcNow.Ticks+'.bak'))
    } else {[IO.File]::Move($temp,$list)}
}
Write-Host "Anime Toon installed at $dest"
Write-Host 'F1 > Mods > Anime Toon. Disable old Anime Toon and standalone Character Render Fix NROs before playing.'

