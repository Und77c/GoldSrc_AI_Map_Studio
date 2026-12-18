param(
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]+$')][string]$Name
)
# Run in a fresh PowerShell process at the project root.
$ErrorActionPreference = 'Stop'
$q = "$PWD/build_qa/round24"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:GAMS_BENCH_DIRECT = '0'
$raw = (New-Item -ItemType Directory "$q/$Name").FullName
function Invoke-WalkRun ($label, $exe, $scene='Abyss_mdl', $fixed=1, $trace=0) {
    $env:GAMS_MOTION_FIXED = "$fixed"
    $env:GAMS_MOTION_MAP = "$PWD/build_qa/round12/turbine/$scene.map"
    $env:GAMS_MOTION_CSV = "$raw/$label.csv"
    if ($trace) { $env:GAMS_PRESENT_TRACE='1' } else { $env:GAMS_PRESENT_TRACE=$null }
    & "$q/bin/$exe.exe" --gtest_filter=ViewPerformance.MapMotion *> "$raw/$label.log"
    if ($LASTEXITCODE) { throw "Check $raw/$label.log" }
}
$order = 'Old1','New1','New2','Old2','New3','Old3','Old4','New4'
foreach ($prefix in '', 'reef', 'live') {
    if (!$prefix) { Invoke-WalkRun ref1 round22 }
    foreach ($tag in $order) {
        if ($prefix -eq 'live' -and $tag -eq 'New3') { break }
        $exe = if ($tag.StartsWith('Old')) { 'baseline' } else { 'gams_ui_tests' }
        if (!$prefix) { Invoke-WalkRun ($tag.ToLowerInvariant()) $exe }
        else { Invoke-WalkRun "$prefix$tag" $exe Reef ([int]($prefix -eq 'reef')) }
    }
    if (!$prefix) { Invoke-WalkRun ref2 round22 }
}
Invoke-WalkRun traceOld tracebase Abyss_mdl 1 1
Invoke-WalkRun traceNew gams_ui_tests Abyss_mdl 1 1
Invoke-WalkRun reefTraceNew gams_ui_tests Reef 1 1
Invoke-WalkRun reefTraceOld tracebase Reef 1 1
python -B benchmarks/round24/measure.py $raw "$raw/results"
if ($LASTEXITCODE) { throw "Validation failed for $raw" }
