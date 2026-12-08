# Packs one of your mods into a zip to send to others.
#   .\share.ps1 mymod          (the folder name under mods\ ; the zip lands in your Downloads)
param([Parameter(Mandatory)][string]$Mod)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$source = "$root\mods\$Mod"
if (-not (Test-Path "$source\mod.cpp")) { throw "There is no mods\$Mod\mod.cpp" }
& "$root\build.ps1"

$stage = "$root\build\share\$Mod"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force "$stage\source" | Out-Null
Copy-Item "$root\dist\wml\mods\$Mod.dll" $stage
if (Test-Path "$source\$Mod.ini") { Copy-Item "$source\$Mod.ini" $stage }
Copy-Item "$source\*" "$stage\source" -Recurse
Copy-Item "$root\LICENSE" $stage
Set-Content "$stage\HOW TO INSTALL.txt" @"
In WARNO UltiMod: Node Editor > Share mods > Import a shared mod, pick this zip, then Play with mods.
https://github.com/Samy109/WARNOUltiMod/releases/latest
Single player only. This is code: only install it if you trust the sender.
"@

$zip = Join-Path $env:USERPROFILE "Downloads\$Mod.zip"
Compress-Archive -Path $stage -DestinationPath $zip -Force
Write-Output "Packed $zip"