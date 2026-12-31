# Compare two KKS_BATCH_TRACE logs without printing paths or user data.
param([Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$After, [switch]$CompareViews, [switch]$ReportCoverage,
      [ValidateRange(0,255)][double]$MaxMeanDelta)
$compareColor = $PSBoundParameters.ContainsKey('MaxMeanDelta')
$ErrorActionPreference = 'Stop'
function Read-OutfitTrace([string]$File) {
    $rows = @{}
    $sample = $null
    $cards = @{}
    $key = $null
    $gpu = $null
    foreach ($line in Get-Content -LiteralPath $File -Encoding UTF8) {
        if ($line -match ' sample=([0-9a-f]{8}) ') { $sample = $Matches[1] }
        if ($line -match '^(view|body)=([01]) visible=(\d+)$') {
            $angle = $Matches[1] + $Matches[2]
            if (!$key -or !$rows[$key].Loaded -or $rows[$key].Views.ContainsKey($angle)) {
                throw 'Unexpected view in trace'
            }
            $rows[$key].Views[$angle] = [int]$Matches[3]
            continue
        }
        if ($line -match '^mean=((?:view|body)[01]) rgb1000=(\d+)/(\d+)/(\d+)$') {
            $angle = $Matches[1]
            if (!$key -or !$rows[$key].Views[$angle] -or $rows[$key].Colors.ContainsKey($angle)) {
                throw 'Unexpected color measurement in trace'
            }
            $rows[$key].Colors[$angle] = @([int]$Matches[2], [int]$Matches[3], [int]$Matches[4])
            continue
        }
        if ($line -match '^gpu=(\d+) failed=0$') { $gpu = [int]$Matches[1] }
        if ($line -notmatch '^case=(\d+/\d+/\d+) ids=(-?\d+/-?\d+) ok=([01]) warnings=(\d+)') { continue }
        # An unrelated file in the library can shift the source indices.
        # The ordered sample checksum below still has to match. Compare
        # the ordinal within that sample and retain group and slot IDs.
        $index, $group, $slot = $Matches[1] -split '/'
        if (!$cards.ContainsKey($index)) { $cards[$index] = $cards.Count }
        $key = "$($cards[$index])/$group/$slot"
        if ($rows.ContainsKey($key)) { throw 'Duplicate slot in trace' }
        $rows[$key] = [pscustomobject]@{
            Views = @{}
            Colors = @{}
            IDs = $Matches[2]
            Loaded = [int]$Matches[3]
            Warnings = [int]$Matches[4]
            Cross = $line -match ' cross=[1-9]'
            Masks = $line -match ' maps=[1-9]'
            Cloth = $line -match ' maps=\d+/[1-9]'
            Dynamics = $line -match ' springs=\d+/[1-9]'
            UV = $line -match ' material=[1-9]'
            Scalars = $line -match ' material=\d+/[1-9]'
        }
    }
    if (!$sample -or !$rows.Count) { throw 'Incomplete trace' }
    if (($CompareViews -or $ReportCoverage -or $compareColor) -and ($null -eq $gpu -or $gpu -ne @($rows.Values | Where-Object Loaded).Count)) {
        throw 'Failed or missing GPU readback'
    }
    return @{ Sample = $sample; Rows = $rows }
}
$a = Read-OutfitTrace $Before
$b = Read-OutfitTrace $After
if ($a.Sample -ne $b.Sample -or $a.Rows.Count -ne $b.Rows.Count) { throw 'Different sample sets' }
$stats = [ordered]@{ Slots = $a.Rows.Count; Before = 0; After = 0; Recovered = 0; Lost = 0; BothSetBlocked = 0;
    BeforeClean = 0; AfterClean = 0; ComparedViews = 0; Cross = 0; Masks = 0; Cloth = 0; Dynamics = 0; UV = 0; Scalars = 0 }
if ($ReportCoverage) {
    foreach ($key in 'ViewCount','ViewDifferent','ViewMaxDelta','BodyCount','BodyDifferent','BodyMaxDelta') {
        $stats[$key] = 0
    }
}
if ($compareColor) { $stats.PeakMeanDelta = 0.0 }
foreach ($id in $a.Rows.Keys) {
    $old = $a.Rows[$id]
    $new = $b.Rows[$id]
    if (!$new -or $new.IDs -ne $old.IDs) { throw 'Different slot IDs' }
    if ($CompareViews -or $ReportCoverage -or $compareColor) {
        if ($old.Loaded -ne $new.Loaded) { throw "Different load result at $id" }
        if ($old.Loaded) {
            $frames = @('view0','view1')
            if ($old.Views.Count -gt 2 -or $new.Views.Count -gt 2) { $frames += 'body0','body1' }
            foreach ($angle in $frames) {
                if (!$old.Views[$angle] -or !$new.Views[$angle]) { throw "Missing coverage at $id, $angle" }
                $delta = [Math]::Abs($old.Views[$angle] - $new.Views[$angle])
                if ($CompareViews -and $delta) { throw "Alpha coverage differs at $id, $angle" }
                if ($ReportCoverage) {
                    $prefix = if ($angle.StartsWith('body')) { 'Body' } else { 'View' }
                    $stats[$prefix + 'Count']++
                    if ($delta) { $stats[$prefix + 'Different']++ }
                    $stats[$prefix + 'MaxDelta'] = [Math]::Max($stats[$prefix + 'MaxDelta'], $delta)
                }
                if ($compareColor) {
                    if (!$old.Colors[$angle] -or !$new.Colors[$angle]) { throw "Missing color at $id, $angle" }
                    foreach ($k in 0..2) {
                        $diff = [Math]::Abs($old.Colors[$angle][$k] - $new.Colors[$angle][$k]) / 1000.0
                        $stats.PeakMeanDelta = [Math]::Max($stats.PeakMeanDelta, $diff)
                        if ($diff -gt $MaxMeanDelta) { throw "Mean channel differs by $diff at $id, $angle" }
                    }
                }
                $stats.ComparedViews++
            }
        }
    }
    $stats.Before += $old.Loaded
    $stats.After += $new.Loaded
    if ($new.Loaded -gt $old.Loaded) { $stats.Recovered++ }
    if ($new.Loaded -lt $old.Loaded) { $stats.Lost++ }
    if ($old.Loaded -and !$old.Warnings) { $stats.BeforeClean++ }
    if (!$new.Loaded) {
        if ($new.IDs -match '^[1-9]\d*/[1-9]\d*$') { $stats.BothSetBlocked++ }
        continue
    }
    if (!$new.Warnings) { $stats.AfterClean++ }
    foreach ($field in 'Cross','Masks','Cloth','Dynamics','UV','Scalars') {
        if ($new.$field) { $stats[$field]++ }
    }
}
[pscustomobject]$stats
if ($stats.Lost) { throw 'Previously loaded slots now fail' }
