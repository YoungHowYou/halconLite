param(
  [string]$Script = 'tests\hdev\engine_acceptance.hdev',
  [int]$Iterations = 1,
  [int]$TimeoutSec = 120,
  [string]$Runtime = '',
  [ValidateSet('CoreOnly', 'OnlyConc', 'OnlyConcpp', 'OnlyEngine', 'AllOurs')]
  [string]$OursCombo = 'CoreOnly'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$scriptPath = (Resolve-Path (Join-Path $root $Script)).Path
$outRoot = Join-Path $root 'build\acceptance\engine'
New-Item -ItemType Directory -Force -Path $outRoot | Out-Null
if ($Runtime -eq '') { $Runtime = Join-Path $root 'build\acceptance\validation' }
$runtime = $Runtime

function Normalize-EngineOutput([string]$text) {
  $normalized = $text -replace '(?i)\b0x[0-9a-f]+\b', '0xADDR'
  $normalized = $normalized -replace '\bH[0-9A-Fa-f]{6,}\b', 'HADDR'
  $normalized = $normalized -replace '(?m)^(Pointer\s+:)\s+\d+\s*$', '$1 ADDR'
  $normalized = $normalized -replace '(?m)^(ConsumerThread\s+:)\s+\d+\s*$', '$1 THREAD'
  $normalized = $normalized -replace '(?m)^(ProducerThreads\s+:)\s+\[[\d,\s]+\]\s*$', '$1 [THREADS]'
  return $normalized
}

function Invoke-EngineRun([string]$side, [int]$iteration) {
  if ($side -eq 'original') {
    & (Join-Path $root 'tools\deploy_runtime.ps1') -Shipped -Runtime $runtime | Out-Null
  } else {
    if ($OursCombo -eq 'AllOurs') {
      & (Join-Path $root 'tools\deploy_runtime.ps1') -WithConcpp -WithConc -WithHalcon -Runtime $runtime | Out-Null
    } else {
      $comboArgs = @{ $OursCombo = $true }
      & (Join-Path $root 'tools\deploy_runtime.ps1') -Runtime $runtime @comboArgs | Out-Null
    }
  }
  $base = Join-Path $outRoot ("{0}-{1:D2}" -f $side, $iteration)
  $stdout = $base + '.stdout.txt'
  $stderr = $base + '.stderr.txt'
  $p = Start-Process -FilePath (Join-Path $runtime 'hrun.exe') `
        -ArgumentList @('-P', '-d', $scriptPath) -WorkingDirectory $runtime `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr `
        -WindowStyle Hidden -PassThru
  $null = $p.Handle
  if (-not $p.WaitForExit($TimeoutSec * 1000)) {
    $p.Kill()
    $p.WaitForExit()
    throw "$side timed out after $TimeoutSec seconds; see $stdout and $stderr"
  }
  $p.WaitForExit()
  $p.Refresh()
  if ($p.ExitCode -ne 0) {
    throw "$side failed with exit code $($p.ExitCode); see $stdout and $stderr"
  }
  $text = (Get-Content $stdout -Raw -ErrorAction SilentlyContinue) +
          (Get-Content $stderr -Raw -ErrorAction SilentlyContinue)
  $normalized = Normalize-EngineOutput $text
  $normalizedPath = $base + '.normalized.txt'
  [IO.File]::WriteAllText($normalizedPath, $normalized)
  return $normalizedPath
}

for ($iteration = 1; $iteration -le $Iterations; $iteration++) {
  $original = Invoke-EngineRun 'original' $iteration
  $ours = Invoke-EngineRun 'ours' $iteration
  $referenceText = [IO.File]::ReadAllText($original)
  $oursText = [IO.File]::ReadAllText($ours)
  if ($referenceText -ne $oursText) {
    throw "engine output differs in iteration $iteration; compare $original with $ours"
  }
  Write-Host "[ok] engine acceptance iteration $iteration/$Iterations"
}

Write-Host "RESULT: OK ($Iterations iteration(s), identical normalized output)"
