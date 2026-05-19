param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win"
)

$ErrorActionPreference = "Stop"

$archDir = Join-Path $RepoRoot "docs_cowokr\Architecture"
$front = Join-Path $RepoRoot "RTSP-Analyzer"
$back = Join-Path $RepoRoot "RTSP-Analyzer - back"

function Norm([string]$s){ return $s.Replace('\\','/') }

function Get-Module([string]$p) {
  if ($p -match '^src/ui/qt/') { return 'ui-qt' }
  if ($p -match '^src/ui/qml/') { return 'ui-qml' }
  if ($p -match '^src/analysis/') { return 'analysis' }
  if ($p -match '^src/probe/engine/') { return 'probe-engine' }
  if ($p -match '^src/probe/') { return 'probe-core' }
  if ($p -match '^src/infrastructure/network/') { return 'infra-network' }
  if ($p -match '^src/infrastructure/logging/') { return 'infra-logging' }
  if ($p -match '^src/infrastructure/resource/') { return 'infra-resource' }
  if ($p -match '^src/infrastructure/settings/') { return 'infra-settings' }
  if ($p -match '^src/application/controllers/') { return 'application-controller' }
  if ($p -match '^src/common/') { return 'common' }
  if ($p -match '^src/utility/string/') { return 'utility-string' }
  if ($p -match '^src/utility/time/') { return 'utility-time' }
  if ($p -match '^src/interface/dtos/') { return 'dto' }
  if ($p -match '^src/protocol/') { return 'protocol-schema' }
  if ($p -eq 'src/main.cpp' -or $p -eq 'src/probe/main_probe.cpp') { return 'entry' }
  if ($p -eq 'src/test_env.cpp') { return 'test-env' }
  return 'misc'
}

function Get-Role([string]$file, [string]$module) {
  if ($file -like '*main_probe.cpp') { return 'probe service entrypoint' }
  if ($file -like '*main.cpp') { return 'application entrypoint' }
  if ($file -like '*RTSPAnalysisPage*') { return 'main analysis page orchestration' }
  if ($file -like '*ProbeClient*') { return 'probe transport client' }
  if ($file -like '*ProbeControlCenter*') { return 'probe command router and session lifecycle' }
  if ($file -like '*CaptureContext*') { return 'per-stream capture context' }
  if ($file -like '*TShark*') { return 'tshark integration pipeline' }
  if ($file -like '*Parser*') { return 'protocol parser logic' }
  if ($file -like '*Scorer*' -or $file -like '*Updater*') { return 'metrics/scoring update logic' }
  if ($file -like '*Exporter*') { return 'analysis report export' }
  if ($module -eq 'infra-logging') { return 'logging utility' }
  if ($module -eq 'infra-network') { return 'network infrastructure' }
  if ($module -eq 'infra-resource') { return 'resource monitoring' }
  if ($module -eq 'utility-time' -or $module -eq 'utility-string') { return 'utility helper' }
  if ($module -eq 'common') { return 'shared type/contract definitions' }
  if ($module -eq 'protocol-schema') { return 'wire schema definition' }
  return 'source module file'
}

function Is-Core([string]$p) {
  if ($p -like '*.bak') { return $false }
  if ($p -eq 'src/test_env.cpp') { return $false }
  return $true
}

function Trim-ProjectPrefix([string]$path, [string]$prefix) {
  if ($path.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    return $path.Substring($prefix.Length)
  }
  return $path
}

$items = @()

$frontFiles = & git -C $RepoRoot ls-files -- 'RTSP-Analyzer/src/**' | ForEach-Object { Norm $_ }
foreach ($f in $frontFiles) {
  $rel = Trim-ProjectPrefix $f 'RTSP-Analyzer/'
  $module = Get-Module $rel
  $items += [pscustomobject]@{
    path = $f
    project = 'frontend'
    module = $module
    role = (Get-Role $rel $module)
    core = (Is-Core $rel)
    ignore_by_default = ($rel -like '*.bak')
  }
}

$backFiles = & git -C $RepoRoot ls-files -- 'RTSP-Analyzer - back/src/**' | ForEach-Object { Norm $_ }
foreach ($f in $backFiles) {
  $rel = Trim-ProjectPrefix $f 'RTSP-Analyzer - back/'
  $module = Get-Module $rel
  $items += [pscustomobject]@{
    path = $f
    project = 'backend'
    module = $module
    role = (Get-Role $rel $module)
    core = (Is-Core $rel)
    ignore_by_default = $false
  }
}

$extras = @(
  [pscustomobject]@{ path='RTSP-Analyzer/CMakeLists.txt'; project='frontend'; module='build'; role='build graph and link definition'; core=$true; ignore_by_default=$false },
  [pscustomobject]@{ path='RTSP-Analyzer - back/CMakeLists.txt'; project='backend'; module='build'; role='build graph and runtime deployment'; core=$true; ignore_by_default=$false },
  [pscustomobject]@{ path='build'; project='workspace'; module='generated'; role='build outputs'; core=$false; ignore_by_default=$true },
  [pscustomobject]@{ path='RTSP-Analyzer/ffmpeg'; project='frontend'; module='vendor'; role='third-party ffmpeg'; core=$false; ignore_by_default=$true },
  [pscustomobject]@{ path='RTSP-Analyzer - back/ffmpeg'; project='backend'; module='vendor'; role='third-party ffmpeg'; core=$false; ignore_by_default=$true }
)

$all = @($items + $extras) | Sort-Object path
$outFile = Join-Path $archDir 'file_manifest.json'
$all | ConvertTo-Json -Depth 4 | Set-Content -Encoding UTF8 $outFile
Write-Host "Updated: $outFile"
Write-Host "Entries: $($all.Count)"
