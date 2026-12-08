# Dot-sourced by the other scripts: returns the WARNO folder found through Steam.
function Find-Warno([string]$Given) {
    if ($Given) { return $Given }
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if ($steam) {
        $libraries = @($steam)
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path $vdf) {
            $libraries += Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"' |
                ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\', '\' }
        }
        foreach ($library in $libraries) {
            $game = Join-Path $library 'steamapps\common\WARNO'
            if (Test-Path (Join-Path $game 'WARNO.exe')) { return $game }
        }
    }
    throw 'WARNO was not found through Steam. Pass -Game "X:\path\to\WARNO".'
}
