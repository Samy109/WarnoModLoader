# Play with mods: put the loader in, start WARNO, take it out when you quit.
# Started from Steam on its own, the game then runs without the loader.
#   .\play.ps1 [-Game "X:\path\to\WARNO"]
param(
    [string]$Game,
    [switch]$Direct,            # start WARNO.exe itself instead of through Steam
    [string[]]$GameArguments,   # used with -Direct
    [int]$StartTimeout = 180
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\find_game.ps1"
$Game = Find-Warno $Game

if (-not (Test-Path "$PSScriptRoot\dist\XINPUT9_1_0.dll")) { & "$PSScriptRoot\build.ps1" }
if (Get-Process WARNO -ErrorAction SilentlyContinue) { throw 'WARNO is already running. Close it first.' }

& "$PSScriptRoot\install.ps1" -Game $Game
try {
    if ($Direct) {
        $start = @{ FilePath = "$Game\WARNO.exe"; WorkingDirectory = $Game }
        if ($GameArguments) { $start.ArgumentList = $GameArguments }
        Start-Process @start
    } else {
        Start-Process 'steam://rungameid/1611600'
    }

    Write-Output 'Starting WARNO. Leave this window open: it removes the loader when you quit.'
    $deadline = (Get-Date).AddSeconds($StartTimeout)
    while (-not (Get-Process WARNO -ErrorAction SilentlyContinue)) {
        if ((Get-Date) -gt $deadline) { throw 'WARNO did not start.' }
        Start-Sleep -Milliseconds 500
    }
    # Wait until it is gone and stays gone (it may restart itself).
    do {
        while (Get-Process WARNO -ErrorAction SilentlyContinue) { Start-Sleep -Seconds 1 }
        Start-Sleep -Seconds 5
    } while (Get-Process WARNO -ErrorAction SilentlyContinue)
}
finally {
    if (Get-Process WARNO -ErrorAction SilentlyContinue) {
        Write-Warning 'WARNO is still running, so the loader stays for now. Run uninstall.ps1 after closing it.'
    } else {
        & "$PSScriptRoot\uninstall.ps1" -Game $Game
    }
}
