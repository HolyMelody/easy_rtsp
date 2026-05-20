param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win",
  [int]$WarnPackSizeMB = 700
)

$ErrorActionPreference = "Stop"
Set-Location $RepoRoot

$stats = git count-objects -vH
$packLine = $stats | Where-Object { $_ -like 'size-pack:*' }
$countLine = $stats | Where-Object { $_ -like 'in-pack:*' }

$reportDir = Join-Path $RepoRoot 'artifacts\archive\docs_cowokr\changelog'
New-Item -ItemType Directory -Force $reportDir | Out-Null
$report = Join-Path $reportDir ("repo_size_report_" + (Get-Date -Format "yyyyMMdd_HHmmss") + ".md")

$sizePackText = ($packLine -replace 'size-pack:\s*','').Trim()
$lines = @()
$lines += '# Repo Size Report'
$lines += ''
$lines += "Generated: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
$lines += ''
$lines += '## git count-objects -vH'
$lines += '```text'
$lines += $stats
$lines += '```'

$lines | Set-Content -Encoding UTF8 $report
Write-Host "Generated: $report"
Write-Host "size-pack: $sizePackText"
