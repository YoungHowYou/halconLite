# tools/deploy_runtime.ps1 -- put the acceptance runtime into a known state.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\deploy_runtime.ps1
#   powershell ... -Shipped
#   powershell ... -CoreOnly
#   powershell ... -Status
#
# Without a switch this deploys the default acceptance combination, which is
# this tree's hrun.exe together with this tree's hdevenginecpp.dll. Everything
# else stays shipped so results can be compared against the original runtime.
#
# -OnlyConc / -OnlyConcpp / -OnlyEngine swap exactly one DLL, and the other
# mixed modes keep the same pre-rename binaries in build\pre-rename. Mixing one
# internally renamed DLL with shipped originals would load two independent core
# runtimes in one process, which is not a valid combination.
#
# Passing -WithConcpp -WithConc -WithHalcon selects the complete HalconLite
# runtime. That mode deploys the original-name bridge DLLs plus the renamed
# lite*.dll modules they forward to. A standalone no-bridge deployment is
# produced by tools\deploy_renamed_runtime.ps1 instead.
#
# The shipped originals always come from bin/, never from a .bak next to the
# runtime: bin/ is what tools/run_tests.ps1 verifies as unmodified. Deployment
# replaces links rather than modifying them in place, then creates hard links so
# validation does not duplicate DLLs.

param(
  [switch]$Shipped,
  [switch]$CoreOnly,
  [switch]$WithConcpp,
  [switch]$WithConc,
  [switch]$WithHalcon,
  [switch]$OnlyConc,
  [switch]$OnlyConcpp,
  [switch]$OnlyEngine,
  [switch]$Status,
  [string]$Runtime = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ($Runtime -eq '') {
  $Runtime = Join-Path $root 'build\acceptance\validation'
}
if (-not (Test-Path $Runtime)) { throw "runtime directory not found: $Runtime" }

$build = Join-Path $root 'build\vs2019-x64\out\bin\Release'
$preRename = Join-Path $root 'build\pre-rename'
$binCandidates = @(
  (Join-Path $root 'bin'),
  'C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64'
)
$bin = $binCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
$renamedExtras = @('litecore.dll', 'litecapi.dll', 'litecpp.dll',
                   'litedevengine.dll')
if (-not $bin) {
  throw 'shipped HALCON bin directory not found (checked repo bin and the official install)'
}

# Conceptual name -> shipped original and the two valid HalconLite sources:
# the current bridge-hosted renamed runtime, and the pre-rename binaries used
# for mixed original/ours combinations.
$files = @(
  @{ Name = 'hrun.exe';          Shipped = 'hrun.exe';
     OursRenamed = 'literun.exe';          OursMixed = 'hrun.exe' },
  @{ Name = 'hdevenginecpp.dll'; Shipped = 'hdevenginecpp.dll';
     OursRenamed = 'hdevenginecpp.dll';    OursMixed = 'hdevenginecpp.dll' },
  @{ Name = 'halcon.dll';        Shipped = 'halcon.dll';
     OursRenamed = 'halcon.dll';           OursMixed = 'halcon.dll' },
  @{ Name = 'halconc.dll';       Shipped = 'halconc.dll';
     OursRenamed = 'halconc.dll';          OursMixed = 'halconc.dll' },
  @{ Name = 'halconcpp.dll';     Shipped = 'halconcpp.dll';
     OursRenamed = 'halconcpp.dll';        OursMixed = 'halconcpp.dll' }
)

function UseRenamedRuntimeDeployment {
  return (-not $Shipped) -and (-not $OnlyConc) -and
         (-not $OnlyConcpp) -and (-not $OnlyEngine) -and
         (-not $CoreOnly) -and [bool]$WithConcpp -and
         [bool]$WithConc -and [bool]$WithHalcon
}

$renamedDeployment = UseRenamedRuntimeDeployment

function OursFile([object]$f) {
  if ($renamedDeployment) { return $f.OursRenamed }
  return $f.OursMixed
}

function OursRoot {
  if ($renamedDeployment) { return $build }
  return $preRename
}

function OursPath([object]$f) {
  return Join-Path (OursRoot) (OursFile $f)
}

function WantOurs([object]$f) {
  if ($Shipped) { return $false }
  if ($OnlyConc)   { return $f.Name -eq 'halconc.dll' }
  if ($OnlyConcpp) { return $f.Name -eq 'halconcpp.dll' }
  if ($OnlyEngine) { return $f.Name -eq 'hdevenginecpp.dll' }
  if ($CoreOnly) { return $f.Name -eq 'halcon.dll' }
  if ($f.Name -eq 'halconcpp.dll') { return [bool]$WithConcpp }
  if ($f.Name -eq 'halconc.dll') { return [bool]$WithConc }
  if ($f.Name -eq 'halcon.dll') { return [bool]$WithHalcon }
  return $true
}

function Hash([string]$p) {
  if (-not (Test-Path $p)) { return 'ABSENT' }
  return (Get-FileHash $p -Algorithm SHA256).Hash
}

function DeployFile([string]$source, [string]$target, [string]$name) {
  if (-not (Test-Path $source)) { throw "missing source: $source" }
  $before = Hash $target
  $want = Hash $source
  if ($before -eq $want) {
    "{0,-20} already current  {1}" -f $name, $want.Substring(0, 16)
    return
  }
  Remove-Item $target -Force -ErrorAction SilentlyContinue
  New-Item -ItemType HardLink -Path $target -Target $source | Out-Null
  $after = Hash $target
  if ($after -ne $want) { throw "hard-link deployment failed for $name" }
  "{0,-20} deployed        {1}" -f $name, $after.Substring(0, 16)
}

if ($Status) {
  Write-Host "runtime: $Runtime"
  $ours = 0; $ship = 0; $mixed = 0
  foreach ($f in $files) {
    $cur = Hash (Join-Path $Runtime $f.Name)
    $sh = Hash (Join-Path $bin $f.Shipped)
    $ren = Hash (Join-Path $build $f.OursRenamed)
    $old = Hash (Join-Path $preRename $f.OursMixed)
    $tag = if ($cur -eq $sh) { 'shipped'; $ship++ }
           elseif ($cur -eq $ren -or $cur -eq $old) { 'ours'; $ours++ }
           else { 'unknown'; $mixed++ }
    "{0,-20} {1,-8} {2}" -f $f.Name, $tag,
        $cur.Substring(0, [Math]::Min(16, $cur.Length))
  }
  $hasRenamedExtras = ($renamedExtras | Where-Object {
    Test-Path (Join-Path $Runtime $_)
  }).Count -eq $renamedExtras.Count
  $combo = if ($ship -eq 5) { 'shipped: baseline for hdev_sweep.py' }
           elseif ($ours -eq 5 -and $ship -eq 0) {
             if ($renamedDeployment -or $hasRenamedExtras) {
               'E: bridge-hosted renamed runtime (all ours)'
             } else {
               'E: ours hrun + hdevenginecpp + halconcpp + halconc + halcon'
             }
           }
           elseif ($ours -eq 4 -and $ship -eq 1) { 'D: ours hrun + hdevenginecpp + halconcpp + halconc' }
           elseif ($ours -eq 3 -and $ship -eq 2) { 'C: ours hrun + hdevenginecpp + halconcpp' }
           elseif ($ours -eq 2 -and $ship -eq 3) { 'B: ours hrun + hdevenginecpp (default acceptance)' }
           elseif ($ours -eq 1 -and $ship -eq 4) {
             $coreCurrent = Hash (Join-Path $Runtime 'halcon.dll')
             if ($coreCurrent -eq (Hash (Join-Path $build 'halcon.dll')) -or
                 $coreCurrent -eq (Hash (Join-Path $preRename 'halcon.dll'))) {
               'CoreOnly: only halcon.dll is ours'
             } else {
               $n = ($files | Where-Object {
                 $h = Hash (Join-Path $Runtime $_.Name)
                 $h -eq (Hash (Join-Path $build $_.OursRenamed)) -or
                 $h -eq (Hash (Join-Path $preRename $_.OursMixed))
               } | ForEach-Object { $_.Name }) -join ', '
               "single-swap: ours $n"
             }
           }
           else { 'mixed / unknown' }
  Write-Host ""
  Write-Host "combination: $combo"
  return
}

if (-not (Test-Path $build)) { throw "build output not found: $build (run the build first)" }
if (-not $Shipped -and -not $renamedDeployment -and
    -not (Test-Path $preRename)) {
  throw "pre-rename binaries not found: $preRename"
}

Write-Host "runtime: $Runtime"
foreach ($f in $files) {
  $source = if (WantOurs $f) { OursPath $f } else { Join-Path $bin $f.Shipped }
  DeployFile $source (Join-Path $Runtime $f.Name) $f.Name
}

if ($renamedDeployment) {
  foreach ($name in $renamedExtras) {
    DeployFile (Join-Path $build $name) (Join-Path $Runtime $name) $name
  }
} else {
  foreach ($name in $renamedExtras) {
    Remove-Item (Join-Path $Runtime $name) -Force -ErrorAction SilentlyContinue
  }
}

$mode = if ($Shipped) { 'shipped (baseline)' }
        elseif ($OnlyConc) { 'single-swap: shipped everything, ours halconc (pre-rename build)' }
        elseif ($OnlyConcpp) { 'single-swap: shipped everything, ours halconcpp (pre-rename build)' }
        elseif ($OnlyEngine) { 'single-swap: shipped everything, ours hdevenginecpp (pre-rename build)' }
        elseif ($CoreOnly) { 'CoreOnly: shipped hrun + hdevenginecpp + halconcpp + halconc, ours halcon (pre-rename build)' }
        elseif ($renamedDeployment) { 'E: ours hrun + hdevenginecpp + halconcpp + halconc + halcon through legacy-name bridges' }
        elseif ($WithHalcon) { 'ours hrun + hdevenginecpp + halcon (pre-rename build)' }
        elseif ($WithConc) { 'ours hrun + hdevenginecpp + halconc (pre-rename build)' }
        elseif ($WithConcpp) { 'ours hrun + hdevenginecpp + halconcpp (pre-rename build)' }
        else { 'ours hrun + hdevenginecpp (pre-rename build)' }
Write-Host ""
Write-Host "combination: $mode"
