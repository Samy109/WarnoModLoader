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
$Game = (Find-Warno $Game).TrimEnd('\', '/')

if (-not (Test-Path "$PSScriptRoot\dist\XINPUT9_1_0.dll")) {
    if (-not (Test-Path "$PSScriptRoot\build.ps1")) {
        throw 'dist\XINPUT9_1_0.dll is missing. Download the release again; antivirus may have removed it.'
    }
    & "$PSScriptRoot\build.ps1"
}
if (Get-Process WARNO -ErrorAction SilentlyContinue) { throw 'WARNO is already running. Close it first.' }

# A loader you put in yourself with install.ps1 stays in afterwards.
$session = "$Game\wml\session.txt"
$permanent = (Test-Path "$Game\wml\installed.txt") -and -not (Test-Path $session)

& "$PSScriptRoot\install.ps1" -Game $Game
if (-not $permanent) {
    Set-Content $session $PID -Encoding ascii
    Start-Process powershell -WindowStyle Minimized -ArgumentList ' -NoProfile -ExecutionPolicy Bypass',
        "-File `"$PSScriptRoot\remove_after.ps1`" -Game `"$Game`" -Owner $PID"
}
try {
    if ($Direct) {
        $start = @{ FilePath = "$Game\WARNO.exe"; WorkingDirectory = $Game }
        if ($GameArguments) { $start.ArgumentList = $GameArguments }
        Start-Process @start
    } else {
        Start-Process 'steam://rungameid/1611600'
    }

    Write-Output 'Starting WARNO. This window waits until you quit the game.'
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
    if ($permanent) {
        Write-Output 'The loader was installed with install.ps1, so it stays. Run uninstall.ps1 to remove it.'
    } elseif (Get-Process WARNO -ErrorAction SilentlyContinue) {
        Write-Warning 'WARNO is still running, so the loader stays for now. Run uninstall.ps1 after closing it.'
    } else {
        & "$PSScriptRoot\uninstall.ps1" -Game $Game
    }
}
