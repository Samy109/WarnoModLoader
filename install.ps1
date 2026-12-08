# Copies the built loader and mods into the game folder.
#   .\install.ps1 [-Game "X:\path\to\WARNO"]      (found through Steam if omitted)
# An existing wml.ini is kept, so your settings survive reinstalls.
param([string]$Game)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\find_game.ps1"
$Game = Find-Warno $Game
$dist = Join-Path $PSScriptRoot 'dist'

if (-not (Test-Path "$Game\WARNO.exe")) { throw "WARNO.exe not found in $Game" }
if (-not (Test-Path "$dist\XINPUT9_1_0.dll")) { throw 'dist\XINPUT9_1_0.dll is missing. Run build.ps1, or download the release again.' }
if (Get-Process WARNO -ErrorAction SilentlyContinue) { throw 'Close WARNO before installing.' }

# Never overwrite an XInput wrapper that some other tool put there.
$target = "$Game\XINPUT9_1_0.dll"
if ((Test-Path $target) -and -not (Test-Path "$Game\wml\installed.txt")) {
    throw "$target already exists and was not installed by this loader."
}

New-Item -ItemType Directory -Force "$Game\wml\mods", "$Game\wml\graphs" | Out-Null
Copy-Item "$dist\XINPUT9_1_0.dll" $target -Force
Copy-Item "$dist\wml\mods\*.dll" "$Game\wml\mods" -Force
if (-not (Test-Path "$Game\wml\wml.ini")) { Copy-Item "$dist\wml\wml.ini" "$Game\wml\wml.ini" }
Remove-Item "$Game\wml\session.txt" -ErrorAction SilentlyContinue    # not just for one session
Set-Content "$Game\wml\installed.txt" "WARNO Mod Loader, installed $(Get-Date -Format s)" -Encoding utf8
Write-Output "Installed into $Game. Log file after launch: $Game\wml\wml.log"
