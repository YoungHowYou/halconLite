#requires -Version 5.1
<#
.SYNOPSIS
    Copy the HALCON SDK headers from a local licensed installation into include/.

.DESCRIPTION
    The public repository intentionally ships no MVTec HALCON headers, import
    libraries or binaries. Run this script once after cloning to populate the
    git-ignored include/ directory from your own HALCON 24.11 installation.

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\sync_headers.ps1

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\sync_headers.ps1 -HalconRoot "D:\MVTec\HALCON-24.11-Progress-Steady"
#>
param(
    [string]$HalconRoot = $env:HALCONROOT
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$dst = Join-Path $repoRoot 'include'

if ([string]::IsNullOrWhiteSpace($HalconRoot)) {
    $fallback = 'C:\Program Files\MVTec\HALCON-24.11-Progress-Steady'
    if (Test-Path (Join-Path $fallback 'include\HalconC.h')) {
        $HalconRoot = $fallback
    }
}

if ([string]::IsNullOrWhiteSpace($HalconRoot) -or
    -not (Test-Path (Join-Path $HalconRoot 'include\HalconC.h'))) {
    Write-Error "HALCON SDK include directory not found. Install HALCON 24.11 or pass -HalconRoot <path-to-halcon>. Current HALCONROOT='$env:HALCONROOT'."
    exit 1
}

$src = Join-Path $HalconRoot 'include'
New-Item -ItemType Directory -Force -Path $dst | Out-Null
Copy-Item -Path (Join-Path $src '*') -Destination $dst -Recurse -Force

# Remove generated private headers left over from older checkouts; they now
# live under source/hlib/host/.
$legacyGenerated = Join-Path $dst 'hlib\errtext_table.h'
if (Test-Path $legacyGenerated) {
    Remove-Item -Force $legacyGenerated
}

$count = (Get-ChildItem -Path $dst -Recurse -Filter *.h).Count
Write-Host "Synced $count headers from '$src' to '$dst'."
Write-Host "Next: cmake --preset vs2019-x64; cmake --build --preset release"
