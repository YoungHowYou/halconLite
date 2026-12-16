# tools/run_hdevengine_examples.ps1 -- run the official hdevengine C++ examples
# against a deployed acceptance runtime and archive normalized output.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\run_hdevengine_examples.ps1 -BuildExamples
#   powershell ... tools\run_hdevengine_examples.ps1 -Results build\acceptance\hdevengine-examples\results\shipped
#
# -BuildExamples configures and builds the official examples once into
# build\acceptance\hdevengine-examples\build (links against the installed
# HALCON import libraries; requires HALCONEXAMPLES to be set).
# A run prepends the acceptance runtime directory to PATH so the examples
# load the deployed combination of shipped/ours DLLs, executes every example
# in its own subprocess with a timeout, and writes <example>.exit / .out /
# .err plus a summary.txt into -Results. Handle addresses, pointers and OS
# thread ids are normalized; numbers, types, error codes are not.

param(
  [switch]$BuildExamples,
  [string]$Results = '',
  [string]$Runtime = '',
  [int]$TimeoutSec = 120
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ($env:HALCONEXAMPLES -eq $null -or $env:HALCONEXAMPLES -eq '') {
  throw 'HALCONEXAMPLES is not set'
}
if ($Runtime -eq '') { $Runtime = Join-Path $root 'build\acceptance\validation' }
$examples = Join-Path $env:HALCONEXAMPLES 'hdevengine\cpp'
$work = Join-Path $root 'build\acceptance\hdevengine-examples'
$buildDir = Join-Path $work 'build'
$exeDir = Join-Path $buildDir 'Release'

$names = @(
  'error_handling', 'exec_extproc', 'exec_procedures', 'exec_program',
  'exec_programs_mt', 'producer_consumer_mt', 'use_jit_compiler',
  'use_vector_variables', 'use_debug_server'
)

if ($BuildExamples) {
  if (-not (Test-Path $examples)) { throw "examples not found: $examples" }
  cmake -S $examples -B $buildDir
  cmake --build $buildDir --config Release
  Write-Host "examples built in $exeDir"
  return
}

if ($Results -eq '') { throw '-Results is required (unless -BuildExamples)' }
if (-not (Test-Path $exeDir)) { throw "example build not found: $exeDir (run -BuildExamples first)" }
foreach ($n in $names) {
  if (-not (Test-Path (Join-Path $exeDir "$n.exe"))) { throw "missing example exe: $n.exe" }
}
New-Item -ItemType Directory -Force $Results | Out-Null

function Normalize([string]$text) {
  if ($null -eq $text) { return '' }
  $t = $text -replace '(?i)\b0x[0-9a-f]+\b', '0xPTR'
  $t = $t -replace '\bH[0-9A-Fa-f]{6,}\b', 'HADDR'
  $t = $t -replace '\b(?:thread|Thread|THREAD)\s*id\s*[:=]?\s*\d+\b', 'THREAD'
  return $t
}

# Make the deployed runtime visible to every example via process PATH,
# which child processes inherit.
$oldPath = $env:PATH
$env:PATH = "$Runtime;$oldPath"
$summary = @()
try {
  foreach ($n in $names) {
    $rawOut = Join-Path $Results "$n.raw.stdout.txt"
    $rawErr = Join-Path $Results "$n.raw.stderr.txt"
    $out = Join-Path $Results "$n.out"
    $errF = Join-Path $Results "$n.err"
    $exitF = Join-Path $Results "$n.exit"
    Remove-Item $rawOut, $rawErr -Force -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath (Join-Path $exeDir "$n.exe") `
          -WorkingDirectory $exeDir `
          -RedirectStandardOutput $rawOut -RedirectStandardError $rawErr `
          -WindowStyle Hidden -PassThru
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutSec * 1000)) {
      try { $p.Kill() } catch {}
      $p.WaitForExit()
      'TIMEOUT' | Set-Content $exitF
      '' | Set-Content $out
      '' | Set-Content $errF
      $summary += "$n TIMEOUT"
      Write-Host "$n TIMEOUT"
      continue
    }
    $p.WaitForExit()
    [System.IO.File]::WriteAllText($out,
      (Normalize ([IO.File]::ReadAllText($rawOut, [Text.Encoding]::Default))))
    [System.IO.File]::WriteAllText($errF,
      (Normalize ([IO.File]::ReadAllText($rawErr, [Text.Encoding]::Default))))
    $code = $p.ExitCode
    "$code" | Set-Content $exitF
    $summary += "$n exit=$code"
    Write-Host "$n exit=$code"
  }
}
finally {
  $env:PATH = $oldPath
}
$summary | Set-Content (Join-Path $Results 'summary.txt')
Write-Host "results in $Results"
