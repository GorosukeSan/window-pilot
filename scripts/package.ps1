<#
.SYNOPSIS
    Packs bin\window-pilot.exe for a GitHub release: dist\window-pilot-<version>-win-x64.zip and its .sha256 file.
#>
[CmdletBinding()]
param([string]$OutDir)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $root 'dist' }
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)

$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -TotalCount 1).Trim()
$exe = Join-Path $root 'bin\window-pilot.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw 'bin\window-pilot.exe does not exist. Run build.bat first.' }

# Byte 0x3C holds the position of the PE header, which starts with a signature and the machine type.
$bytes = [IO.File]::ReadAllBytes($exe)
$machine = [BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes, 0x3C) + 4)
if ($machine -ne 0x8664) { throw ('window-pilot.exe is not an x64 program (machine type 0x{0:X}). Run build.bat again.' -f $machine) }

# A release where these differ would not install or would report the wrong version.
$plugin = Get-Content -Raw -LiteralPath (Join-Path $root '.claude-plugin\plugin.json') | ConvertFrom-Json
if ($plugin.version -ne $version) { throw "plugin.json has version $($plugin.version), VERSION has $version." }
$built = (& $exe --version | ConvertFrom-Json).version
if ($built -ne $version) { throw "window-pilot.exe has version $built, VERSION has $version. Run build.bat again." }
if (-not (Select-String -LiteralPath (Join-Path $root 'CHANGELOG.md') -SimpleMatch "## $version" -Quiet)) { throw "CHANGELOG.md has no entry for $version." }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$zip = Join-Path $OutDir "window-pilot-$version-win-x64.zip"
$files = @($exe, (Join-Path $root 'LICENSE'), (Join-Path $root 'README.md'), (Join-Path $root 'CHANGELOG.md'))
Compress-Archive -LiteralPath $files -DestinationPath $zip -Force
# Get-FileHash is missing in Windows PowerShell when a PowerShell 7 session started it through another program.
$hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($zip))).Replace('-', '').ToLowerInvariant()
[IO.File]::WriteAllText("$zip.sha256", "$hash  $(Split-Path -Leaf $zip)`n")
Write-Host "$zip`n$hash"
