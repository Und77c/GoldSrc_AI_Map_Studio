[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$release = Join-Path $repo 'build_qa/editor/Release'
$market = Join-Path $repo 'build_qa/gams-marketplace'
$package = Join-Path $market 'plugins/gams-map-studio'
$bin = Join-Path $package 'bin'
$qt = Join-Path $repo '.deps'
New-Item -ItemType Directory -Force -Path $bin | Out-Null
Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'package') -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $market -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $release 'gams_mcp.exe') -Destination $bin -Force
$import = New-Item -ItemType Directory -Force -Path (Join-Path $bin 'map-import')
Get-ChildItem -LiteralPath (Join-Path $release 'map-import') -File |
    Where-Object { $_.Extension -ne '.pdb' -and $_.Name -ne 'complete' } |
    Copy-Item -Destination $import.FullName -Force
foreach ($module in 'Core','Gui','Widgets','Network','Concurrent') {
    Copy-Item -LiteralPath (Join-Path $qt "bin/Qt6$module.dll") -Destination $bin -Force
}
$platforms = New-Item -ItemType Directory -Force -Path (Join-Path $bin 'platforms')
Copy-Item -LiteralPath (Join-Path $qt 'plugins/platforms/qoffscreen.dll') -Destination $platforms.FullName -Force
Write-Output $market
