param(
  [string[]]$Name = @(),
  [int]$Iterations = 7,
  [int]$TimeoutSec = 120,
  [string]$Runtime = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if ($Runtime -eq '') { $Runtime = Join-Path $root 'build\acceptance\validation' }
New-Item -ItemType Directory -Force -Path $Runtime | Out-Null
$outRoot = Join-Path $root 'build\acceptance\operators'
$Name = $Name | ForEach-Object { $_ -split ',' }
if ($Name.Count -eq 0) {
  $Name = @('tuple_length', 'tuple_string', 'create_dict', 'set_dict_tuple',
            'gen_image_const', 'get_image_size', 'copy_image', 'gen_region_runs',
            'gen_contour_polygon_xld', 'create_shape_model', 'find_shape_model',
            'create_data_code_2d_model', 'find_data_code_2d', 'open_window',
            'create_message_queue', 'enqueue_message', 'dequeue_message')
}
if ($Iterations -lt 2) { throw 'Iterations must be at least 2' }

function Normalize([string]$text) {
  $result = $text -replace '(?i)\b0x[0-9a-f]+\b', '0xADDR'
  $result = $result -replace '\bH[0-9A-Fa-f]{6,}\b', 'HADDR'
  $result = $result -replace '(?m)^Elapsed\s+:.*$', 'Elapsed : TIMING'
  $result = $result -replace '(?m)^Audit(Start|End)\s+:.*$', 'Audit$1 : TIMING'
  return $result
}

function Compare-Output([string]$operator, [string]$reference, [string]$candidate) {
  if ($reference -eq $candidate) { return $true }
  if ($operator -in @('handle_to_integer', 'integer_to_handle')) {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^Address\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^Address\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -in @('get_image_pointer1', 'get_image_pointer3')) {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^Pointer\w*\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^Pointer\w*\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -in @('obj_to_integer', 'count_seconds', 'get_current_hthread_id')) {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^Value\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^Value\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -eq 'get_mbutton') {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^ClickThread\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^ClickThread\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -eq 'tuple_environment') {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^Value\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^Value\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -eq 'tuple_rand') {
    $left = $reference -split "\r?\n" | Where-Object { $_ -notmatch '^(Value|MinValue|MaxValue)\s+:' }
    $right = $candidate -split "\r?\n" | Where-Object { $_ -notmatch '^(Value|MinValue|MaxValue)\s+:' }
    return ($left -join "`n") -eq ($right -join "`n")
  }
  if ($operator -notin @('find_shape_model', 'find_scaled_shape_model')) { return $false }
  $tolerances = @{ Row = 0.51; Column = 0.51; Score = 0.05 }
  $left = $reference -split "\r?\n"
  $right = $candidate -split "\r?\n"
  if ($left.Count -ne $right.Count) { return $false }
  for ($index = 0; $index -lt $left.Count; ++$index) {
    if ($left[$index] -eq $right[$index]) { continue }
    $match = [regex]::Match($left[$index], '^(\w+)\s+:\s+(-?[0-9.eE+-]+)\s*$')
    if (-not $match.Success) { return $false }
    $name = $match.Groups[1].Value
    if (-not $tolerances.ContainsKey($name)) { return $false }
    $expected = [double]::Parse($match.Groups[2].Value,
                                [Globalization.CultureInfo]::InvariantCulture)
    $actualMatch = [regex]::Match($right[$index], '^\w+\s+:\s+(-?[0-9.eE+-]+)\s*$')
    if (-not $actualMatch.Success) { return $false }
    $actual = [double]::Parse($actualMatch.Groups[1].Value,
                              [Globalization.CultureInfo]::InvariantCulture)
    if ([Math]::Abs($expected - $actual) -gt $tolerances[$name]) { return $false }
  }
  return $true
}

function Number([string]$text, [string]$name) {
  $match = [regex]::Match($text, "(?m)^$([regex]::Escape($name))\s+:\s+([0-9.eE+-]+)\s*$")
  if (-not $match.Success) { return $null }
  return [double]::Parse($match.Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
}

function Median([double[]]$values) {
  $sorted = $values | Sort-Object
  $middle = [int]($sorted.Count / 2)
  if ($sorted.Count % 2 -eq 0) { return ($sorted[$middle - 1] + $sorted[$middle]) / 2.0 }
  return $sorted[$middle]
}

function Invoke-Side([string]$operator, [string]$side, [int]$iteration) {
  if ($side -eq 'original') {
    & (Join-Path $root 'tools\deploy_runtime.ps1') -Shipped -Runtime $Runtime | Out-Null
  } else {
    & (Join-Path $root 'tools\deploy_runtime.ps1') -CoreOnly -Runtime $Runtime | Out-Null
  }
  $script = Join-Path $root "tests\hdev\operators\$operator.hdev"
  if (-not (Test-Path $script)) { throw "Missing fixture: $script" }
  $dir = Join-Path $outRoot "$operator\$side-$iteration"
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  $marker = Join-Path $dir 'warmup.marker'
  Remove-Item $marker -Force -ErrorAction SilentlyContinue
  $stdout = Join-Path $dir 'stdout.txt'
  $stderr = Join-Path $dir 'stderr.txt'
  $process = Start-Process -FilePath (Join-Path $runtime 'hrun.exe') `
      -ArgumentList @('-P', '-d', $script) -WorkingDirectory $dir -WindowStyle Hidden `
      -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
  $null = $process.Handle
  $samples = @()
  $watch = [Diagnostics.Stopwatch]::StartNew()
  $sampling = $false
  while (-not $process.HasExited) {
    if (-not $sampling -and (Test-Path $marker)) { $sampling = $true }
    if ($sampling) {
      try {
        $process.Refresh()
        $samples += $process.PagedMemorySize64
      } catch {
      }
    }
    if ($watch.ElapsedMilliseconds -gt $TimeoutSec * 1000) {
      $process.Kill()
      $process.WaitForExit()
      throw "$operator/$side iteration $iteration timed out; see $stdout and $stderr"
    }
    Start-Sleep -Milliseconds 10
    $process.Refresh()
  }
  $process.WaitForExit()
  $process.Refresh()
  $text = (Get-Content $stdout -Raw -ErrorAction SilentlyContinue) +
          (Get-Content $stderr -Raw -ErrorAction SilentlyContinue)
  $normalized = Normalize $text
  [IO.File]::WriteAllText((Join-Path $dir 'normalized.txt'), $normalized)
  $status = [regex]::Match($text, '(?m)^AuditStatus\s+:\s+["'']([^"'']+)["'']').Groups[1].Value
  $auditIterations = Number $text 'AuditIterations'
  if ($process.ExitCode -ne 0) {
    throw "$operator/$side failed with exit code $($process.ExitCode): $text"
  }
  if ($status -ne 'PASS') {
    throw "$operator/$side functional assertion failed: $text"
  }
  if ($auditIterations -eq $null) { throw "$operator/$side did not report AuditIterations" }
  $elapsed = Number $text 'Elapsed'
  if ($elapsed -eq $null) { throw "$operator/$side did not report Elapsed" }
  $first = if ($samples.Count -gt 0) { $samples[0] } else { 0 }
  $last = if ($samples.Count -gt 0) { $samples[-1] } else { 0 }
  return @{
    Text = $normalized
    Elapsed = [double]$elapsed
    Iterations = [int]$auditIterations
    MemoryDelta = [long]($last - $first)
    Samples = $samples.Count
    ExitCode = $process.ExitCode
  }
}

$results = @()
$failures = @()
foreach ($operator in $Name) {
  Write-Host "== $operator =="
  $fixture = Join-Path $root "tests\hdev\operators\$operator.hdev"
  if (-not (Test-Path $fixture)) {
    Write-Host "[pending] $operator has no fixture"
    continue
  }
  $originalTimes = @()
  $ourTimes = @()
  $reference = $null
  $lastOriginal = $null
  $lastOurs = $null
  $failed = $false
  for ($iteration = 1; $iteration -le $Iterations; ++$iteration) {
    $original = Invoke-Side $operator 'original' $iteration
    if ($reference -eq $null) { $reference = $original.Text }
    $ours = Invoke-Side $operator 'ours' $iteration
    if (-not (Compare-Output $operator $original.Text $ours.Text)) {
      $failed = $true
      $failures += "$operator functional output differs in iteration $iteration"
      Write-Host "[FAIL] $operator functional output differs" -ForegroundColor Red
      break
    }
    $originalTimes += $original.Elapsed
    $ourTimes += $ours.Elapsed
    $lastOriginal = $original
    $lastOurs = $ours
  }
  if ($failed) {
    $result = [ordered]@{
      name = $operator
      iterations = $Iterations
      original_ms = $null
      ours_ms = $null
      ratio = $null
      comparison = 'exact normalized output'
      functional = 'FAIL'
      original_memory_delta = $lastOriginal.MemoryDelta
      ours_memory_delta = $lastOurs.MemoryDelta
      memory_limit = $null
      memory = 'PENDING'
      performance = 'PENDING'
      result = 'FAIL'
    }
    $results += [pscustomobject]$result
    $result | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 `
        -Path (Join-Path $outRoot "$operator\result.json")
    continue
  }
  $originalMedian = Median $originalTimes
  $ourMedian = Median $ourTimes
  $ratio = if ($originalMedian -le 0.0) {
    if ($ourMedian -le 0.0) { 1.0 } else { 999.0 }
  } else {
    $ourMedian / $originalMedian
  }
  $memoryLimit = [Math]::Max(2MB, $lastOurs.Iterations * 1024)
  $memoryPass = $lastOurs.MemoryDelta -le $memoryLimit
  $performancePass = $ratio -le 2.0
  $passed = $memoryPass -and $performancePass
  $result = [ordered]@{
    name = $operator
    iterations = $Iterations
    functional = 'PASS'
    original_ms = [Math]::Round($originalMedian * 1000.0, 4)
    ours_ms = [Math]::Round($ourMedian * 1000.0, 4)
    ratio = [Math]::Round($ratio, 4)
    comparison = if ($operator -eq 'find_shape_model') {
      'Row/Column tolerance 0.51; Score tolerance 0.05'
    } else {
      'exact normalized output'
    }
    original_memory_delta = $lastOriginal.MemoryDelta
    ours_memory_delta = $lastOurs.MemoryDelta
    memory_limit = $memoryLimit
    memory = if ($memoryPass) { 'PASS' } else { 'FAIL' }
    performance = if ($performancePass) { 'PASS' } else { 'FAIL' }
    result = if ($passed) { 'PASS' } else { 'FAIL' }
  }
  $results += [pscustomobject]$result
  $result | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 `
      -Path (Join-Path $outRoot "$operator\result.json")
  if (-not $passed) {
    $failures += "$operator memory=$($result.memory) performance=$($result.performance)"
  }
  $tag = if ($passed) { 'ok' } else { 'FAIL' }
  Write-Host ("[{0}] {1} original={2}ms ours={3}ms ratio={4:N2} memory={5} bytes" -f
              $tag, $operator, $result.original_ms, $result.ours_ms, $result.ratio,
              $result.ours_memory_delta)
}
$manifestPath = Join-Path $outRoot 'manifest.tsv'
$manifest = Import-Csv $manifestPath -Delimiter "`t"
foreach ($result in $results) {
  $row = $manifest | Where-Object { $_.name -eq $result.name }
  if ($row -ne $null) {
    $row.functional = $result.functional
    $row.memory = $result.memory
    $row.performance = $result.performance
  }
}
$manifest | Export-Csv $manifestPath -Delimiter "`t" -NoTypeInformation
$results | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 `
    -Path (Join-Path $outRoot 'pilot-results.json')
if ($failures.Count -gt 0) {
  $failures | ForEach-Object { Write-Host $_ -ForegroundColor Red }
  throw "$($failures.Count) audit check(s) failed"
}
Write-Host "RESULT: OK ($($results.Count) operators)"
