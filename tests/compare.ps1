# Compare two KKS_BATCH_TRACE logs without printing paths or user data.
param([Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$After, [switch]$CompareViews)
$ErrorActionPreference = 'Stop'
function Read-OutfitTrace([string]$File) {
    $rows = @{}
    $sample = $null
    $key = $null
    $gpu = $null
    foreach ($line in Get-Content -LiteralPath $File -Encoding UTF8) {
        if ($line -match ' sample=([0-9a-f]{8}) ') { $sample = $Matches[1] }
        if ($line -match '^view=([01]) visible=(\d+)$') {
            $angle = $Matches[1]
            if (!$key -or !$rows[$key].Loaded -or $rows[$key].Views.ContainsKey($angle)) {
                throw 'Unexpected view in trace'
            }
            $rows[$key].Views[$angle] = [int]$Matches[2]
            continue
        }
        if ($line -match '^gpu=(\d+) failed=0$') { $gpu = [int]$Matches[1] }
        if ($line -notmatch '^case=(\d+/\d+/\d+) ids=(-?\d+/-?\d+) ok=([01]) warnings=(\d+)') { continue }
        $key = $Matches[1]
        if ($rows.ContainsKey($key)) { throw 'Duplicate slot in trace' }
        $rows[$key] = [pscustomobject]@{
            Views = @{}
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
    if ($CompareViews -and ($null -eq $gpu -or $gpu -ne @($rows.Values | Where-Object Loaded).Count)) {
        throw 'Failed or missing GPU readback'
    }
    return @{ Sample = $sample; Rows = $rows }
}
$a = Read-OutfitTrace $Before
$b = Read-OutfitTrace $After
if ($a.Sample -ne $b.Sample -or $a.Rows.Count -ne $b.Rows.Count) { throw 'Different sample sets' }
$stats = [ordered]@{ Slots = $a.Rows.Count; Before = 0; After = 0; Recovered = 0; Lost = 0; BothSetBlocked = 0;
    BeforeClean = 0; AfterClean = 0; ComparedViews = 0; Cross = 0; Masks = 0; Cloth = 0; Dynamics = 0; UV = 0; Scalars = 0 }
foreach ($id in $a.Rows.Keys) {
    $old = $a.Rows[$id]
    $new = $b.Rows[$id]
    if (!$new -or $new.IDs -ne $old.IDs) { throw 'Different slot IDs' }
    if ($CompareViews) {
        if ($old.Loaded -ne $new.Loaded) { throw "Different load result at $id" }
        if ($old.Loaded) {
            foreach ($angle in '0','1') {
                if (!$old.Views[$angle] -or $old.Views[$angle] -ne $new.Views[$angle]) {
                    throw "Alpha coverage differs at $id, view $angle"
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
