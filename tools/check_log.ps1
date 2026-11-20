# check_log.ps1 - 0.4.169 (user: a repeatable test run): reads ShowRaceMenuNPC.log after the test run in
# Docs\test-run.md and prints what happened (menus, race changes, preset loads, resets, Done) and anything that needs
# a look (warnings, errors, known bad lines, a menu that never closed = crash). Read-only.
# Usage:  & "<path>\check_log.ps1"            (this game run's log)
#         & "<path>\check_log.ps1" -Old       (the run before: ShowRaceMenuNPC.old.log - use after a crash + restart)
#         & "<path>\check_log.ps1" -Path <file>
param(
    [switch]$Old,
    [string]$Path
)

if (-not $Path) {
    $dir = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Skyrim Special Edition\SKSE'
    $Path = Join-Path $dir ($(if ($Old) { 'ShowRaceMenuNPC.old.log' } else { 'ShowRaceMenuNPC.log' }))
}
if (-not (Test-Path -LiteralPath $Path)) {
    Write-Host "Log not found: $Path" -ForegroundColor Red
    exit 1
}
$lines = Get-Content -LiteralPath $Path

# Counts of one pattern.
function Count-Of([string]$pattern) { ($lines | Select-String -Pattern $pattern).Count }

$version = ($lines | Select-Object -First 1)
Write-Host "== $Path" -ForegroundColor Cyan
Write-Host $version
Write-Host ''

# What happened.
$summary = [ordered]@{
    'NPC menus opened'           = Count-Of 'RealMenu: opening the real RaceMenu on'
    'Player menus opened'        = Count-Of 'Hotkey: Show RaceMenu \(player\)'
    'Menus closed'               = Count-Of '===== RaceSex Menu closed ====='
    'Race / sex changes'         = Count-Of 'RaceSwitch: .* -> .* \((race|sex) change\):'
    'Saved looks put back'       = Count-Of 'RaceSwitch: .* look put back'
    'Preset loads (NPC)'         = Count-Of 'RealMenu: preset loaded in the menu'
    'Reset race look'            = Count-Of 'RaceSwitch: Reset race look - .* back to'
    'Leave and undo closes'      = Count-Of 'RaceSwitch: Leave and undo - look back to the start'
    'Head part old mesh removed' = Count-Of 'head part change - old .* taken off'
    'Done on an NPC'             = Count-Of 'RealMenu: Done on an NPC'
    'Reset Lazy Follower'        = Count-Of 'Reset Lazy Follower - '
}
Write-Host 'What happened' -ForegroundColor Cyan
$summary.GetEnumerator() | ForEach-Object { '  {0,-28} {1}' -f $_.Key, $_.Value } | Write-Host
Write-Host ''

# Needs a look.
$problems = New-Object System.Collections.Generic.List[string]
$opened = ($lines | Select-String '===== RaceSex Menu opened =====' | Select-Object -Last 1)
$closed = ($lines | Select-String '===== RaceSex Menu closed =====' | Select-Object -Last 1)
if ($opened -and (-not $closed -or $closed.LineNumber -lt $opened.LineNumber)) {
    $problems.Add("A menu opened at line $($opened.LineNumber) never closed - crash or game quit inside RaceMenu. Last line: $($lines[-1])")
}
$known = @(
    @{ p = 'neck morph \d+\.\d+ \(menu''s 3402823'; why = 'Weight: first neck step used the fallback - check for a neck gap' }
    @{ p = 'not put back(?! - not made for)'; why = 'a look / part / texture was not put back' }
    @{ p = 'not cleaned'; why = 'a first race visit was not cleaned' }
    @{ p = 'FAILED'; why = 'something failed' }
    @{ p = 'could not'; why = 'something could not be done' }
    @{ p = 'Leave and undo stopped'; why = 'Leave and undo did not finish' }
    @{ p = 'no start look'; why = 'a reset was pressed before the start look was kept (2 s)' }
)
foreach ($k in $known) {
    $hits = $lines | Select-String -Pattern $k.p
    if ($hits) {
        $problems.Add("$($k.why): $($hits.Count) line(s), first at line $($hits[0].LineNumber): $($hits[0].Line.Trim())")
    }
}
$warns = $lines | Select-String -Pattern '\] \[(warning|error|critical)\] '
$unique = $warns | Group-Object { $_.Line -replace '^\[[\d:.]+\] ', '' } | Sort-Object Count -Descending
foreach ($g in $unique) {
    $problems.Add("$($g.Count)x $($g.Name)")
}

if ($problems.Count -eq 0) {
    Write-Host 'Needs a look: nothing - no warnings, errors or known bad lines.' -ForegroundColor Green
} else {
    Write-Host "Needs a look ($($problems.Count))" -ForegroundColor Yellow
    $problems | ForEach-Object { Write-Host "  - $_" -ForegroundColor Yellow }
}
