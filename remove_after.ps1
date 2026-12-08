# Started by play.ps1. If the Play window is closed early, this removes the loader once WARNO is
# closed, so the game is not left modded. It exits by itself after a normal session.
param([string]$Game, [int]$Owner)
$ErrorActionPreference = 'Stop'
$Host.UI.RawUI.WindowTitle = 'WARNO mod loader cleanup'
Write-Output 'Leave this open. It removes the mod loader if the Play window is closed early.'

$session = "$Game\wml\session.txt"
function Test-Mine { (Test-Path $session) -and ((Get-Content $session -TotalCount 1) -eq "$Owner") }

while (Get-Process -Id $Owner -ErrorAction SilentlyContinue) {
    if (-not (Test-Mine)) { return }
    Start-Sleep -Seconds 2
}
do {
    while (Get-Process WARNO -ErrorAction SilentlyContinue) { Start-Sleep -Seconds 1 }
    Start-Sleep -Seconds 5
} while (Get-Process WARNO -ErrorAction SilentlyContinue)
if (Test-Mine) { & "$PSScriptRoot\uninstall.ps1" -Game $Game }
