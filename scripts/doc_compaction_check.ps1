param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win",
  [int]$MaxLines = 800
)

$ErrorActionPreference = "Stop"
Set-Location $RepoRoot

$docsRoot = Join-Path $RepoRoot "docs_cowokr"
$mds = Get-ChildItem $docsRoot -Recurse -File -Filter *.md
$oversized = @()

foreach ($f in $mds) {
  $name = $f.Name
  if ($name -like '*_CURRENT.md' -or $name -like '*_HISTORY.md') {
    continue
  }
  $count = (Get-Content -LiteralPath $f.FullName | Measure-Object -Line).Lines
  if ($count -gt $MaxLines) {
    $oversized += [pscustomobject]@{ path = $f.FullName.Replace($RepoRoot + '\\',''); lines = $count }
  }
}

$reportDir = Join-Path $RepoRoot "artifacts\archive\docs_cowokr\changelog"
New-Item -ItemType Directory -Force $reportDir | Out-Null
$report = Join-Path $reportDir ("doc_compaction_report_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".md")

$out = @()
$out += "# Document Compaction Report"
$out += ""
$out += "Generated: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
$out += "Threshold: $MaxLines lines"
$out += ""
$out += "## Oversized Docs"
if ($oversized.Count -eq 0) {
  $out += "- None"
} else {
  foreach ($i in ($oversized | Sort-Object lines -Descending)) {
    $out += "- $($i.path) ($($i.lines) lines)"
  }
}

$out | Set-Content -Encoding UTF8 $report
Write-Host "Generated: $report"
if ($oversized.Count -gt 0) {
  Write-Warning "Oversized docs found. Apply CURRENT/HISTORY split policy."
}
