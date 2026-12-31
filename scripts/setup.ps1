<#
.SYNOPSIS
    Installs window-pilot.exe from the GitHub release that matches this copy of the repository.
.DESCRIPTION
    Downloads window-pilot-<version>-win-x64.zip and its .sha256 file, checks the hash and puts the files into -Dest.
    Nothing is installed when the hash does not match.
.PARAMETER Dest
    Target folder. Default: bin in the data folder of the Claude Code plugin when that is known, otherwise bin in this repository.
.PARAMETER ZipPath
    Use this local zip instead of downloading one. Its .sha256 file has to lie next to it.
#>
[CmdletBinding()]
param(
    [string]$Dest,
    [string]$ZipPath
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue' # the progress bar makes downloads in Windows PowerShell very slow

$root = Split-Path -Parent $PSScriptRoot
$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -TotalCount 1).Trim()
$zipName = "window-pilot-$version-win-x64.zip"
$releaseUrl = "https://github.com/GorosukeSan/window-pilot/releases/download/v$version"

if (-not $Dest) {
    $base = if ($env:CLAUDE_PLUGIN_DATA) { $env:CLAUDE_PLUGIN_DATA } else { $root }
    $Dest = Join-Path $base 'bin'
}
$Dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Dest)

$work = Join-Path ([IO.Path]::GetTempPath()) "window-pilot-setup-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $work | Out-Null
try {
    if ($ZipPath) {
        $zip = (Resolve-Path -LiteralPath $ZipPath).ProviderPath
        $hashFile = "$zip.sha256"
        if (-not (Test-Path -LiteralPath $hashFile)) { throw "The hash file is missing: $hashFile" }
    } else {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $zip = Join-Path $work $zipName
        $hashFile = "$zip.sha256"
        Write-Host "Downloading $releaseUrl/$zipName"
        Invoke-WebRequest -UseBasicParsing -Uri "$releaseUrl/$zipName" -OutFile $zip
        Invoke-WebRequest -UseBasicParsing -Uri "$releaseUrl/$zipName.sha256" -OutFile $hashFile
    }

    $expected = ((Get-Content -LiteralPath $hashFile -TotalCount 1) -split '\s+')[0]
    if ($expected -notmatch '^[0-9a-fA-F]{64}$') { throw "Not a SHA-256 file: $hashFile" }
    # The cmdlets for hashes and archives fail in Windows PowerShell when a PowerShell 7 session started it through another program.
    $actual = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($zip))).Replace('-', '')
    if ($actual -ne $expected) { throw "The SHA-256 of the zip does not match. Expected $expected, got $actual. Nothing was installed." }

    $files = Join-Path $work 'files'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $files)
    $exe = Join-Path $files 'window-pilot.exe'
    if (-not (Test-Path -LiteralPath $exe)) { throw 'The zip does not contain window-pilot.exe.' }
    $found = (& $exe --version | ConvertFrom-Json).version
    if ($found -ne $version) { throw "The zip contains version $found instead of $version." }

    New-Item -ItemType Directory -Force -Path $Dest | Out-Null
    Copy-Item -Path (Join-Path $files '*') -Destination $Dest -Recurse -Force
    Write-Host "Installed window-pilot $version in $Dest"
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force
}
