# Removes the loader. The wml folder (settings, mods, log) is left in place.
param([string]$Game)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\find_game.ps1"
$Game = Find-Warno $Game
if (Get-Process WARNO -ErrorAction SilentlyContinue) { throw 'Close WARNO first.' }
if (-not (Test-Path "$Game\wml\installed.txt")) { throw "The loader is not installed in $Game" }
Remove-Item "$Game\XINPUT9_1_0.dll", "$Game\wml\installed.txt"
Remove-Item "$Game\wml\session.txt" -ErrorAction SilentlyContinue
Write-Output 'Loader removed. The game now starts unmodified.'
