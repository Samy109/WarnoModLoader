# Builds, then packs the ready-to-play download into .\WarnoModLoader-<version>.zip
#   .\package.ps1 -Version 0.1.0
param([Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
& "$root\build.ps1"

$name = "WarnoModLoader-$Version"
$stage = Join-Path $root "build\package\$name"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force "$stage\dist\wml\mods", "$stage\include\wml" | Out-Null

Copy-Item "$root\dist\XINPUT9_1_0.dll" "$stage\dist"
Copy-Item "$root\dist\wml\wml.ini" "$stage\dist\wml"
# Only the mods in this repository's mods folder, never leftovers in dist.
foreach ($mod in Get-ChildItem "$root\mods" -Directory) {
    Copy-Item "$root\dist\wml\mods\$($mod.Name).dll" "$stage\dist\wml\mods"
}
foreach ($file in 'Play with mods.bat', 'play.ps1', 'install.ps1', 'uninstall.ps1', 'find_game.ps1',
                  'check_match.ps1', 'remove_after.ps1', 'README.md', 'CONTRIBUTING.md', 'LICENSE') {
    Copy-Item "$root\$file" $stage
}
Copy-Item "$root\docs" $stage -Recurse
Copy-Item "$root\include\wml\wml_ai_hooks.h" "$stage\include\wml"    # read by check_match.ps1

$zip = Join-Path $root "$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Output "Packed $zip"
