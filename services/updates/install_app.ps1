param([string]$ApplicationPath, [int]$ParentId, [string]$Sha256, [string]$Ticket)
$ErrorActionPreference = 'Stop'

function Get-PackageTarget([string]$Root, [string]$Relative) {
    $path = $Root
    foreach ($part in $Relative.Split('/')) {
        if (!$part -or $part -match '[<>:"\\|?*\x00-\x1f]|[. ]$' -or
            $part -match '^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\.|$)') {
            throw "Invalid package path: $Relative"
        }
        $path = [IO.Path]::Combine($path, $part)
        if ((Test-Path -LiteralPath $path) -and
            ([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Linked path in installation: $path"
        }
    }
    $full = [IO.Path]::GetFullPath($path)
    if (!$full.StartsWith($Root.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw "Path outside installation: $Relative"
    }
    return $full
}

function Install-GamsPackage([string]$Archive, [string]$ExpectedHash, [string]$Executable, [scriptblock]$Restart) {
    Add-Type -AssemblyName System.IO.Compression
    $exe = [IO.Path]::GetFullPath($Executable)
    $root = [IO.Path]::GetDirectoryName($exe)
    if (![IO.File]::Exists($exe)) { throw "Editor executable not found: $exe" }
    $hash = [Security.Cryptography.SHA256]::Create()
    $id = [BitConverter]::ToString($hash.ComputeHash([Text.Encoding]::UTF8.GetBytes($root.ToUpperInvariant())))
    $mutex = [Threading.Mutex]::new($false, "Local\GAMS-AppUpdate-$id")
    $locked = $false
    $work = $null
    $keepBackup = $false
    $done = [Collections.Generic.List[object]]::new()
    try {
        try { $locked = $mutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $locked = $true }
        if (!$locked) { throw 'Another update is installing in this directory.' }
        $work = Get-PackageTarget $root ('.gams-update-' + [Guid]::NewGuid().ToString('N'))
        $fresh = [IO.Directory]::CreateDirectory([IO.Path]::Combine($work, 'new')).FullName
        $backup = [IO.Directory]::CreateDirectory([IO.Path]::Combine($work, 'old')).FullName
        $stream = [IO.File]::OpenRead($Archive)
        try {
            $actual = [BitConverter]::ToString($hash.ComputeHash($stream)).Replace('-', '')
            if ($actual -ne $ExpectedHash) { throw 'Software package SHA-256 mismatch.' }
            $stream.Position = 0
            $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Read, $true)
            try {
                if ($zip.Entries.Count -gt 16384) { throw 'Too many package entries.' }
                $apps = @($zip.Entries | Where-Object { $_.FullName -match '^([^/]+/)?gams\.exe$' })
                if ($apps.Count -ne 1) { throw 'Expected one portable editor in this package.' }
                $prefix = $apps[0].FullName.Substring(0, $apps[0].FullName.Length - 8)
                $files = @{}
                [long]$total = 0
                foreach ($entry in $zip.Entries) {
                    if (!$entry.FullName.StartsWith($prefix, [StringComparison]::Ordinal)) {
                        throw "Entry outside portable package: $($entry.FullName)"
                    }
                    if (!$entry.Name) { continue }
                    $relative = $entry.FullName.Substring($prefix.Length)
                    if ($relative -ieq 'gams.exe') { $relative = [IO.Path]::GetFileName($exe) }
                    $target = Get-PackageTarget $root $relative
                    if ($files.ContainsKey($target) -or [IO.Directory]::Exists($target)) {
                        throw "Conflicting package entry: $relative"
                    }
                    $total += $entry.Length
                    if ($entry.Length -gt 512MB -or $total -gt 2GB) { throw 'Package exceeds extraction limit.' }
                    $source = Get-PackageTarget $fresh $relative
                    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($source))
                    $output = [IO.File]::Open($source, [IO.FileMode]::CreateNew)
                    try {
                        $inputStream = $entry.Open()
                        try { $inputStream.CopyTo($output) } finally { $inputStream.Dispose() }
                        if ($output.Length -ne $entry.Length) { throw "Incomplete package entry: $relative" }
                    } finally { $output.Dispose() }
                    $files[$target] = [pscustomobject]@{
                        Target = $target; Source = $source; Backup = (Get-PackageTarget $backup $relative)
                        Relative = $relative; Existed = [IO.File]::Exists($target)
                    }
                }
            } finally { $zip.Dispose() }
        } finally { $stream.Dispose() }

        # Publish the entry point last. Only paths supplied by the verified
        # package are touched; unrelated maps, settings and tools stay in place.
        $paths = @($files.Keys | Where-Object { $_ -ine $exe } | Sort-Object) + @($exe)
        foreach ($path in $paths) {
            $file = $files[$path]
            [void](Get-PackageTarget $root $file.Relative)
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            if ($file.Existed) {
                [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file.Backup))
                [IO.File]::Replace($file.Source, $path, $file.Backup)
            } else {
                [IO.File]::Move($file.Source, $path)
            }
            $done.Add($file)
        }
        & $Restart $exe
    } catch {
        $reason = $_.Exception.Message
        for ($i = $done.Count - 1; $i -ge 0; --$i) {
            $file = $done[$i]
            try {
                if ($file.Existed) { [IO.File]::Replace($file.Backup, $file.Target, $file.Source) }
                else { [IO.File]::Delete($file.Target) }
            } catch { $keepBackup = $true }
        }
        if ($keepBackup) { throw "$reason - Backup files for recovery: $work" }
        throw $reason
    } finally {
        try {
            if ($work -and !$keepBackup -and [IO.Directory]::Exists($work) -and
                [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($work)) -eq $root -and
                [IO.Path]::GetFileName($work) -match '^\.gams-update-[0-9a-f]{32}$') {
                [IO.Directory]::Delete($work, $true)
            }
        } finally {
            if ($locked) { $mutex.ReleaseMutex() }
            $mutex.Dispose()
            $hash.Dispose()
        }
    }
}

if ($MyInvocation.InvocationName -eq '.') { return }
try {
    if (![IO.Directory]::Exists($Ticket)) { exit 0 }
    [IO.File]::WriteAllText([IO.Path]::Combine($Ticket, 'ready'), '')
    $parent = Get-Process -Id $ParentId -ErrorAction SilentlyContinue
    while ($parent -and !$parent.WaitForExit(300)) {
        if (![IO.Directory]::Exists($Ticket)) { exit 0 }
    }
    $approved = [IO.Path]::Combine($Ticket, 'approved')
    if (![IO.File]::Exists($approved)) { exit 0 }
    $archive = [IO.Path]::Combine($PSScriptRoot, 'package.zip')
    Install-GamsPackage $archive $Sha256 $ApplicationPath {
        param($editor)
        Start-Process -FilePath $editor -WorkingDirectory ([IO.Path]::GetDirectoryName($editor)) -ErrorAction Stop
    }
    [IO.File]::Delete($approved)
    [IO.File]::Delete([IO.Path]::Combine($Ticket, 'ready'))
    [IO.Directory]::Delete($Ticket)
    [IO.File]::Delete($archive)
    [IO.File]::SetAttributes($PSCommandPath, [IO.FileAttributes]::Normal)
    [IO.File]::Delete($PSCommandPath)
    [IO.Directory]::Delete($PSScriptRoot)
} catch {
    Add-Type -AssemblyName System.Windows.Forms
    [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'GAMS - Update', 'OK', 'Error')
    exit 1
}
