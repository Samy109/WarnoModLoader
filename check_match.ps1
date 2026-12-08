# After playing a skirmish with the tracer on, shows which hooks actually ran.
#   .\check_match.ps1 [-Log <path to wml.log>]
param([string]$Log)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\find_game.ps1"
if (-not $Log) { $Log = Join-Path (Find-Warno) 'wml\wml.log' }
if (-not (Test-Path $Log)) { throw "No log at $Log - start the game first." }
$lines = Get-Content $Log

$problems = $lines | Where-Object { $_ -match ' (ERROR|WARN) |guard: ' }
if ($problems) { Write-Output '--- errors, warnings and guard switches'; $problems | Select-Object -First 20 }

# Highest count seen for each hook, from first-call lines and periodic totals.
$seen = @{}
foreach ($line in $lines) {
    if ($line -match 'trace: (\w+) call #(\d+)' -or $line -match 'trace: (\w+)\s+(\d+)$') {
        $count = [long]$Matches[2]
        if (-not $seen.ContainsKey($Matches[1]) -or $seen[$Matches[1]] -lt $count) { $seen[$Matches[1]] = $count }
    }
}
$all = Select-String -Path "$PSScriptRoot\include\wml\wml_ai_hooks.h" -Pattern '^struct (\w+) \{  //' |
    ForEach-Object { $_.Matches[0].Groups[1].Value }

if ($seen.Count -eq 0) {
    Write-Output 'No AI hook ran. Start a skirmish against the AI (the main menu runs no AI).'
    return
}
Write-Output "--- ran: $($seen.Count) of $($all.Count)"
$seen.GetEnumerator() | Sort-Object Value -Descending | ForEach-Object { '{0,-34} {1}' -f $_.Key, $_.Value }
Write-Output '--- never ran (not reached in this match, or misidentified)'
$all | Where-Object { -not $seen.ContainsKey($_) }
$missions = @($lines | Where-Object { $_ -match 'new mission' }).Count
Write-Output "--- missions created: $missions"
