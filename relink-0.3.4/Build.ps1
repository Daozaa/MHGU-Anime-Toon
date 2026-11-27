[CmdletBinding()]
param(
    [string]$Zig = 'zig',
    [string]$OutDir = (Join-Path $PSScriptRoot 'build')
)

$ErrorActionPreference = 'Stop'
$zigCommand = Get-Command -Name $Zig -CommandType Application
$source = Join-Path $PSScriptRoot 'src/universal'
$module = (New-Item -ItemType Directory -Force -Path (Join-Path $OutDir 'engine_modules/anime_toon')).FullName
$dll = Join-Path $module 'anime_toon.dll'

& $zigCommand.Source cc --target=x86_64-windows-gnu -shared -s -O2 -Wall -Wextra -Werror (Join-Path $source 'anime_toon.c') -lole32 -luuid -o $dll
if ($LASTEXITCODE -ne 0) {
    throw "Anime Toon build failed with exit code $LASTEXITCODE."
}

Copy-Item -LiteralPath (Join-Path $source 'anime.frag.glsl'), (Join-Path $source 'anime_toon.ini') -Destination $module -Force
Get-ChildItem -LiteralPath $source -Filter 'ramp_*.png' -File | Copy-Item -Destination $module -Force
Get-FileHash -LiteralPath $dll
