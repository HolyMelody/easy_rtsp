param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win"
)

$ErrorActionPreference = "Stop"
Set-Location $RepoRoot

$docsRoot = Join-Path $RepoRoot "docs_cowokr"
$reportDir = Join-Path $RepoRoot "artifacts\archive\docs_cowokr\changelog"
New-Item -ItemType Directory -Force $reportDir | Out-Null

$reportPath = Join-Path $reportDir ("doc_gardening_report_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".md")

$mdFiles = Get-ChildItem $docsRoot -Recurse -File -Filter *.md
$duplicateNameGroups = $mdFiles | Group-Object Name | Where-Object { $_.Count -gt 1 }
$stale = $mdFiles | Where-Object { $_.LastWriteTime -lt (Get-Date).AddDays(-30) } | Sort-Object LastWriteTime

$lines = @()
$lines += "# Doc Gardening Report"
$lines += ""
$lines += "Generated: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
$lines += ""
$lines += "## Summary"
$lines += "- Total markdown files: $($mdFiles.Count)"
$lines += "- Duplicate filename groups: $($duplicateNameGroups.Count)"
$lines += "- Stale files (>30 days): $($stale.Count)"
$lines += ""
$lines += "## Duplicate Filename Groups"
if ($duplicateNameGroups.Count -eq 0) {
  $lines += "- None"
} else {
  foreach ($g in $duplicateNameGroups) {
    $lines += "- $($g.Name) ($($g.Count))"
    foreach ($f in $g.Group) {
      $lines += "  - $($f.FullName.Replace($RepoRoot + '\\',''))"
    }
  }
}
$lines += ""
$lines += "## Stale Files"
if ($stale.Count -eq 0) {
  $lines += "- None"
} else {
  foreach ($f in $stale) {
    $lines += "- $($f.FullName.Replace($RepoRoot + '\\','')) (LastWrite: $($f.LastWriteTime.ToString('yyyy-MM-dd')) )"
  }
}

$lines | Set-Content -Encoding UTF8 $reportPath
Write-Host "Generated: $reportPath"
