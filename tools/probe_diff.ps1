<#
.SYNOPSIS
    Run differential probes against the shipped halcon.dll and this build.

.DESCRIPTION
    Every test under tests/ is written so that its output is comparable: values,
    counts and 0/1 assertions, never raw addresses. This script compiles one or
    more of them twice -- once against the shipped import library, once against
    this build -- runs both and compares the output line by line.

    run_tests.ps1 already compiles and runs these programs against this build, so
    a crash or a non-zero exit is caught there. What it cannot see is whether the
    answers still agree with the runtime being reproduced. That comparison is what
    this script adds, and it is the check that actually caught the HctResizeArray
    capacity rules and the HDynLib error codes.

.PARAMETER Probe
    One or more test names without the .c suffix, for example hct_copy_probe.
    Use -All to run every probe that ships with a differential counterpart.

.EXAMPLE
    powershell -File tools/probe_diff.ps1 -Probe hct_copy_probe, defaults_probe
#>
param(
  [string[]] $Probe,
  [switch]   $All,
  [string]   $HalconRoot = 'C:\Program Files\MVTec\HALCON-24.11-Progress-Steady'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat'
$shipLib = Join-Path $HalconRoot 'lib\x64-win64\halcon.lib'
$shipBin = Join-Path $HalconRoot 'bin\x64-win64'
$oursLib = Join-Path $root 'build\vs2019-x64\out\lib\Release\halcon.lib'
$oursBin = Join-Path $root 'build\vs2019-x64\out\bin\Release'
# A fixed scratch directory keeps the payload dll next to the probe that loads it.
$work = Join-Path ([IO.Path]::GetTempPath()) 'halconlite-probe-diff'

foreach ($p in @($shipLib, $oursLib)) {
  if (-not (Test-Path $p)) { throw "missing $p -- build first, or check -HalconRoot" }
}

if ($All) {
  $Probe = foreach ($f in Get-ChildItem (Join-Path $root 'tests') -Filter *.c) {
    $f.BaseName
  }
}
if (-not $Probe) { throw 'pass -Probe name[,name] or -All' }

if (Test-Path $work) { Remove-Item $work -Recurse -Force }
foreach ($d in 'ship', 'ours') { New-Item -ItemType Directory -Path (Join-Path $work $d) -Force | Out-Null }

# The build under test is a dll the probe loads at startup; the shipped side gets
# its dll from the HALCON installation through PATH instead, so only the "ours"
# directory carries a copy.
Copy-Item (Join-Path $oursBin 'halcon.dll') (Join-Path $work 'ours\halcon.dll') -Force

# HALCONEXTENSIONS must be empty: a non-empty value makes the shipped
# HCreateHProc hang with no crash record, which looks like a deadlock in the code
# being tested.
$env:HALCONEXTENSIONS = ''

function Compile-Probe {
  param([string] $Name, [string] $Lib, [string] $OutDir)

  $src = Join-Path $root "tests\$Name.c"
  if (-not (Test-Path $src)) { throw "no such probe: tests\$Name.c" }
  $inc = Join-Path $root 'include'
  $cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /W3 /O2 /I"{2}" /Fe:{3}\{4}.exe "{5}" "{6}" /link /SUBSYSTEM:CONSOLE' -f `
    $vcvars, $work, $inc, $OutDir, $Name, $src, $Lib
  $out = & $env:ComSpec /c $cmd 2>&1 | Out-String
  if (-not (Test-Path (Join-Path $work "$OutDir\$Name.exe"))) {
    Write-Host $out
    throw "compile failed: $Name ($OutDir)"
  }
}

function Run-Probe {
  param([string] $Name, [string] $Dir, [string] $PathPrefix)

  $env:PATH = "$(Join-Path $work $Dir);$PathPrefix;C:\Windows\System32;C:\Windows"
  $text = & $env:ComSpec /c "cd /d `"$(Join-Path $work $Dir)`" && $Name.exe" 2>&1 | Out-String
  return $text
}

$failed = 0
foreach ($name in $Probe) {
  Compile-Probe -Name $name -Lib $shipLib -OutDir 'ship'
  Compile-Probe -Name $name -Lib $oursLib -OutDir 'ours'

  $ship = Run-Probe -Name $name -Dir 'ship' -PathPrefix $shipBin
  $ours = Run-Probe -Name $name -Dir 'ours' -PathPrefix ''

  $sl = $ship -split "`r?`n"
  $ol = $ours -split "`r?`n"
  $diff = @()
  $n = [Math]::Max($sl.Count, $ol.Count)
  for ($i = 0; $i -lt $n; $i++) {
    $a = if ($i -lt $sl.Count) { $sl[$i] } else { '<missing>' }
    $b = if ($i -lt $ol.Count) { $ol[$i] } else { '<missing>' }
    # A process handle address is an allocation detail, not a behaviour: the
    # shipped runtime returns its own pointer and this build returns its own.
    # Mask every occurrence, so "proc=..." and "trace: proc=..." both match.
    $a = $a -replace 'proc=[0-9A-Fa-f]+', 'proc=<addr>'
    $b = $b -replace 'proc=[0-9A-Fa-f]+', 'proc=<addr>'
    if ($a -ne $b) { $diff += "  line $($i + 1)`n    ship: $a`n    ours: $b" }
  }

  if ($diff.Count -eq 0) {
    Write-Host ("[ok]   {0} identical ({1} lines)" -f $name, $sl.Count)
  }
  else {
    Write-Host ("[FAIL] {0} differs" -f $name)
    $diff | ForEach-Object { Write-Host $_ }
    $failed++
  }
}

Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue

if ($failed -gt 0) {
  Write-Host ""
  Write-Host "$failed probe(s) differ from the shipped runtime"
  exit 1
}
Write-Host ""
Write-Host 'all probes identical'
exit 0
