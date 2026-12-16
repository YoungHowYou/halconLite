# tools/deploy_renamed_runtime.ps1 -- deploy the no-HALCON-name runtime.
#
#   Standalone:       only litecore/litecapi/litecpp/litedevengine/literun
#   HDevelopBridge:   official hdevelop.exe plus original-name bridge DLLs
#
# -Clean removes the target directory first. Without it, known runtime files
# are overwritten but unrelated files in the directory are left alone.

param(
  [Parameter(Mandatory = $true)]
  [string]$Runtime,
  [ValidateSet('Standalone', 'HDevelopBridge', 'Status')]
  [string]$Mode = 'Standalone',
  [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build\vs2019-x64\out\bin\Release'
$shippedCandidates = @(
  (Join-Path $root 'bin'),
  'C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64'
)
$shipped = $shippedCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
$runtime = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Runtime)

$renamed = @(
  'litecore.dll', 'litecapi.dll', 'litecpp.dll', 'litedevengine.dll',
  'literun.exe'
)
$bridges = @(
  'halcon.dll', 'halconc.dll', 'halconcpp.dll', 'hdevenginecpp.dll'
)
$legacy = @('hrun.exe') + $bridges

function Hash([string]$path) {
  if (-not (Test-Path $path)) { return 'ABSENT' }
  return (Get-FileHash $path -Algorithm SHA256).Hash
}

if ($Mode -eq 'Status') {
  Write-Host "runtime: $runtime"
  foreach ($name in $renamed + $bridges) {
    $tag = if (Test-Path (Join-Path $runtime $name)) { 'present' } else { 'absent' }
    $hash = Hash (Join-Path $runtime $name)
    "{0,-22} {1,-8} {2}" -f $name, $tag,
        $hash.Substring(0, [Math]::Min(16, $hash.Length))
  }
  return
}

foreach ($name in $renamed + $bridges) {
  if (-not (Test-Path (Join-Path $build $name))) {
    throw "build output not found: $(Join-Path $build $name)"
  }
}

if ($Clean -and (Test-Path $runtime)) {
  Remove-Item $runtime -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $runtime | Out-Null

if ($Mode -eq 'HDevelopBridge') {
  if (-not (Test-Path $shipped)) { throw "shipped bin directory not found: $shipped" }
  $exclude = @('halcon.dll', 'halconc.dll', 'halconcpp.dll',
               'hdevenginecpp.dll', 'hrun.exe')
  robocopy $shipped $runtime /E /R:1 /W:1 /XF $exclude /NFL /NDL /NP |
      Out-Null
  if ($LASTEXITCODE -ge 8) { throw "copying the HDevelop host failed: $LASTEXITCODE" }
}

foreach ($name in $renamed) {
  Copy-Item (Join-Path $build $name) (Join-Path $runtime $name) -Force
}
if ($Mode -eq 'HDevelopBridge') {
  foreach ($name in $bridges) {
    Copy-Item (Join-Path $build $name) (Join-Path $runtime $name) -Force
  }
}
else {
  foreach ($name in $bridges + $legacy) {
    Remove-Item (Join-Path $runtime $name) -Force -ErrorAction SilentlyContinue
  }
}

Write-Host "runtime: $runtime"
Write-Host "mode:    $Mode"
foreach ($name in $renamed) {
  $source = Join-Path $build $name
  $target = Join-Path $runtime $name
  if ((Hash $source) -ne (Hash $target)) {
    throw "deployment hash mismatch for $name"
  }
  "{0,-22} deployed {1}" -f $name, (Hash $target).Substring(0, 16)
}
if ($Mode -eq 'HDevelopBridge') {
  foreach ($name in $bridges) {
    $source = Join-Path $build $name
    $target = Join-Path $runtime $name
    if ((Hash $source) -ne (Hash $target)) {
      throw "deployment hash mismatch for $name"
    }
    "{0,-22} deployed {1}" -f $name, (Hash $target).Substring(0, 16)
  }
}
