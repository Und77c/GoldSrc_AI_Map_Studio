# Run locally in PowerShell 7 after verifying both portable archives.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Directory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").ProviderPath
$folder = (Resolve-Path -LiteralPath $Directory).ProviderPath
$cmake = Get-Content -LiteralPath "$root/CMakeLists.txt" -Raw
if ($cmake -notmatch 'set\(GAMS_RELEASE_REVISION (\d+)\)') { throw 'Missing release revision' }
$revision = [int]$Matches[1]
if ($cmake -notmatch 'project\(GoldSrcAIMapStudio VERSION (\d+\.\d+\.\d+) ') { throw 'Missing project version' }
$projectVersion = $Matches[1]
if ($cmake -notmatch 'set\(GAMS_RELEASE_VERSION "\$\{PROJECT_VERSION\}-beta\.(\d+(?:-fix\.\d+)?)"\)') { throw 'Missing beta release label' }
$version = "$projectVersion-beta.$($Matches[1])"

function Get-GamsAsset([string]$Architecture) {
    $file = Get-Item -LiteralPath "$folder/GAMS-$version-win-$Architecture.zip"
    if ($file.Length -lt 1 -or $file.Length -gt 2GB) { throw 'Invalid package size' }
    $zip = [IO.Compression.ZipFile]::OpenRead($file.FullName)
    try {
        foreach ($item in $zip.Entries) {
            if ($item.Name -match '^(Qt6OpenGL(Widgets)?d?|opengl32sw|libEGL|libGLESv2)\.dll$') {
                throw "Unexpected OpenGL runtime in $Architecture package: $($item.FullName)"
            }
        }
        $entry = $zip.GetEntry("$($file.BaseName)/gams.exe")
        if (!$entry) { throw "Missing editor in $Architecture" }
        $stream = $entry.Open()
        try {
            $image = [IO.MemoryStream]::new()
            $stream.CopyTo($image)
            $bytes = $image.ToArray()
            $machine = [BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes,60)+4)
            $expected = if ($Architecture -eq 'x64') { 0x8664 } else { 0x14c }
            if ($machine -ne $expected) { throw "Wrong architecture in $Architecture" }
        } finally { $stream.Dispose() }
    } finally { $zip.Dispose() }
    return [ordered]@{ bytes=$file.Length; sha256=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
}

$app = Get-GamsAsset 'x64'
$app.version = $version
$app.revision = $revision
$app.x86 = Get-GamsAsset 'x86'
$compilers = Get-Content -LiteralPath "$PSScriptRoot/compilers.json" -Raw | ConvertFrom-Json -NoEnumerate
if ($compilers -isnot [array]) { throw 'Expected a compiler list' }
$record = [ordered]@{ schema=1; app=$app; compilers=$compilers }
$payload = [Text.Encoding]::UTF8.GetBytes(($record | ConvertTo-Json -Depth 8 -Compress))
$key = [Security.Cryptography.CngKey]::Open('GAMS.GitHub.Releases.Und77c.v1')
try {
    $rsa = [Security.Cryptography.RSACng]::new($key)
    $source = Get-Content -LiteralPath "$PSScriptRoot/feed.cpp" -Raw
    $modulus = (($source.Split('constexpr char publicModulus[] =', [StringSplitOptions]::None)[1].Split(';')[0]) -replace '[\s"]', '')
    if ([Convert]::ToHexString($rsa.ExportParameters($false).Modulus) -cne $modulus) { throw 'Wrong signing key' }
    $signature = $rsa.SignData($payload, [Security.Cryptography.HashAlgorithmName]::SHA256, [Security.Cryptography.RSASignaturePadding]::Pkcs1)
} finally {
    if ($rsa) { $rsa.Dispose() }
    $key.Dispose()
}
$envelope = [ordered]@{ payload=[Convert]::ToBase64String($payload); signature=[Convert]::ToBase64String($signature) }
$json = $envelope | ConvertTo-Json -Compress
if ($json.Length -gt 65536) { throw 'Manifest too large' }
[IO.File]::WriteAllText("$folder/latest.json", $json, [Text.UTF8Encoding]::new($false))
Write-Output "Signed $version for x64 and x86"
