param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win"
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $false
Set-Location $RepoRoot

if (-not (Test-Path ".githooks\pre-commit") -or -not (Test-Path ".githooks\pre-push")) {
  throw "Missing hooks in .githooks/."
}

& git config core.hooksPath .githooks

Write-Host "Installed hooksPath=.githooks"
Write-Host "Hooks active: pre-commit, pre-push"
