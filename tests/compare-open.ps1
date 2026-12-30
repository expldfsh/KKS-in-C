# Compare first-open behavior separately from strict per-outfit assembly.
param([Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$After, [switch]$CompareViews)
$ErrorActionPreference = 'Stop'
function Read-OpenTrace([string]$File) {
    $rows = @{}
    $views = @{}
    $sample = $null
    foreach ($line in Get-Content -LiteralPath $File -Encoding UTF8) {
        if ($line -match '^view=([01]) visible=(\d+)$') {
            if ($views.ContainsKey($Matches[1])) { throw 'Duplicate view' }
            $views[$Matches[1]] = [int]$Matches[2]
        } elseif ($line -match '^open=(\d+) legacy=(\d) initial=(\d+) slot=(\d+) visible=(\d)(?: basic=(\d))? missing=(\d+) ') {
            $key = $Matches[1]
            if ($rows.ContainsKey($key)) { throw 'Duplicate card' }
            $rows[$key] = [pscustomobject]@{
                Legacy = [int]$Matches[2]
                Initial = [int]$Matches[3]
                Selected = [int]$Matches[4]
                Visible = [int]$Matches[5]
                Basic = [int]$Matches[6]
                Missing = [int]$Matches[7]
                Views = $views
            }
            $views = @{}
        } elseif ($line -match '^total=(\d+) .*failed=0 .*sample=([0-9a-f]{8})$') {
            if ([int]$Matches[1] -ne $rows.Count) { throw 'Card count mismatch' }
            $sample = $Matches[2]
        }
    }
    if (!$sample -or !$rows.Count -or $views.Count) { throw 'Incomplete first-open trace' }
    return @{ Sample = $sample; Rows = $rows }
}
$a = Read-OpenTrace $Before
$b = Read-OpenTrace $After
if ($a.Sample -ne $b.Sample -or $a.Rows.Count -ne $b.Rows.Count) { throw 'Different sample sets' }
$stats = [ordered]@{ Cards = $a.Rows.Count; Before = 0; After = 0; Saved = 0; Other = 0; Basic = 0;
    LegacyVisible = 0; WithWarnings = 0; Lost = 0; ComparedViews = 0 }
foreach ($id in $a.Rows.Keys) {
    $old = $a.Rows[$id]
    $new = $b.Rows[$id]
    if (!$new -or $old.Initial -ne $new.Initial -or $old.Legacy -ne $new.Legacy) { throw 'Different cards' }
    $stats.Before += $old.Visible
    $stats.After += $new.Visible
    if ($old.Visible -and (!$new.Visible -or (!$old.Basic -and $new.Basic))) { $stats.Lost++ }
    if ($CompareViews) {
        if ($old.Visible -ne $new.Visible -or $old.Basic -ne $new.Basic -or $old.Selected -ne $new.Selected) {
            throw "Different first-open selection at $id"
        }
        if ($new.Visible) {
            foreach ($angle in '0','1') {
                if (!$new.Views[$angle] -or $old.Views[$angle] -ne $new.Views[$angle]) {
                    throw "Alpha coverage differs at $id, view $angle"
                }
                $stats.ComparedViews++
            }
        }
    }
    if (!$new.Visible) { continue }
    $stats.LegacyVisible += $new.Legacy
    if ($new.Missing) { $stats.WithWarnings++ }
    if ($new.Basic) { $stats.Basic++ }
    elseif ($new.Selected -eq $new.Initial) { $stats.Saved++ }
    else { $stats.Other++ }
}
[pscustomobject]$stats
if ($stats.Lost) { throw 'Previously available cards or authored outfits now fail' }
