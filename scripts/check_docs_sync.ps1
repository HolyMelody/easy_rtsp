param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win"
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
Set-Location $RepoRoot

$changed = & git -c core.safecrlf=false diff --name-only HEAD -- 2>$null
if (-not $changed) {
  Write-Host "No working-tree changes detected."
  exit 0
}

$codeChanged = $false
$docsChanged = $false
$manifestChanged = $false

foreach ($f in $changed) {
  $n = $f.Replace('\\','/')
  if ($n -match '^RTSP-Analyzer/src/' -or
      $n -match '^RTSP-Analyzer - back/src/' -or
      $n -eq 'RTSP-Analyzer/CMakeLists.txt' -or
      $n -eq 'RTSP-Analyzer - back/CMakeLists.txt' -or
      $n -eq 'RTSP-Analyzer - back/src/common/Protocol.h') {
    $codeChanged = $true
  }

  if ($n -match '^docs_cowokr/Architecture/' -or $n -match '^docs_cowokr/(frontend|backend|adr|governance|changelog)/') {
    $docsChanged = $true
  }

  if ($n -eq 'docs_cowokr/Architecture/file_manifest.json') {
    $manifestChanged = $true
  }
}

if ($codeChanged -and -not $docsChanged) {
  Write-Error "Code/build/protocol changed but docs_cowokr docs were not updated."
  exit 2
}

if ($codeChanged -and -not $manifestChanged) {
  Write-Warning "Code changed without file_manifest.json update. Run scripts/sync_architecture.ps1"
}

Write-Host "Docs sync check passed."
exit 0
