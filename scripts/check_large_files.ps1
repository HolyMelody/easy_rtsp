param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win",
  [int64]$MaxFileSizeMB = 20
)

$ErrorActionPreference = "Stop"

$maxBytes = $MaxFileSizeMB * 1MB
$bytes = [System.Text.Encoding]::UTF8.GetBytes((& git -C $RepoRoot ls-files -z))
if ($bytes.Length -eq 0) {
  Write-Host "No tracked files."
  exit 0
}

# Split NUL-delimited output.
$tracked = (& git -C $RepoRoot ls-files -z) -split "`0" | Where-Object { $_ }
$violations = @()

foreach ($f in $tracked) {
  $full = Join-Path $RepoRoot $f
  if (-not (Test-Path -LiteralPath $full)) { continue }
  $item = Get-Item -LiteralPath $full -ErrorAction SilentlyContinue
  if (-not $item) { continue }
  if ($item.Length -gt $maxBytes) {
    $violations += [pscustomobject]@{
      path = $f
      size_mb = [math]::Round($item.Length / 1MB, 2)
    }
  }
}

if ($violations.Count -gt 0) {
  Write-Error "Large tracked files detected (>${MaxFileSizeMB}MB). Remove or externalize before commit/push."
  $violations | Sort-Object size_mb -Descending | Select-Object -First 50 | ForEach-Object {
    Write-Host (" - {0} MB`t{1}" -f $_.size_mb, $_.path)
  }
  exit 2
}

Write-Host "Large-file check passed (max ${MaxFileSizeMB}MB)."
exit 0
