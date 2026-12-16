# Memory-stress runner: executes the memstress hdev with the given engine,
# samples process working set every 2s, writes CSV.
#   powershell memstress_run.ps1 <exe> <label> <hdev>
$exe   = $args[0]
$label = $args[1]
$hdev  = $args[2]
$csv   = "memstress_$label.csv"
Remove-Item $csv -ErrorAction SilentlyContinue

$p = Start-Process $exe -ArgumentList "-d", "`"$hdev`"" -PassThru -WorkingDirectory (Get-Location)
$samples = @()
while (-not $p.HasExited) {
  Start-Sleep -Seconds 2
  try {
    $pp = Get-Process -Id $p.Id -ErrorAction Stop
    $samples += [pscustomobject]@{ t = [int]((Get-Date) - $p.StartTime).TotalSeconds
                                 wsMB = [math]::Round($pp.WorkingSet64/1MB,1)
                                 privMB = [math]::Round($pp.PagedMemorySize64/1MB,1) }
  } catch {}
}
$exit = $p.ExitCode
$samples | Export-Csv -NoTypeInformation $csv
$first = $samples[0]; $last = $samples[$samples.Count-1]
$peak = ($samples | Measure-Object wsMB -Maximum).Maximum
$slope = 0.0
if ($samples.Count -gt 1 -and $last.t -gt $first.t) {
  $slope = [math]::Round(($last.wsMB - $first.wsMB) / ($last.t - $first.t), 3)
}
Write-Output "label=$label exit=$exit samples=$($samples.Count) firstWS=$($first.wsMB)MB lastWS=$($last.wsMB)MB peak=$($peak)MB slope=${slope}MB/s"
