#!/usr/bin/env powershell
# Explorer-friendly wrapper for the full deployment flow.

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$SkipDeps,
    [switch]$SkipBuild,
    [switch]$NoLaunch,
    [string]$QtPath = $env:QT_PATH
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $PSCommandPath
$repoRoot = Split-Path -Parent $scriptDir

Clear-Host
Write-Host @"
============================================================
        EasyPlayer RTSP Win - One-Click Deploy & Launch
============================================================

This flow will:
  1. Check/install CMake, MSVC Build Tools, Qt, and Wireshark/TShark.
  2. Configure the root CMake workspace.
  3. Build RTSPAnalyzer Hub and RTSPProbe.
  4. Launch RTSPAnalyzer unless -NoLaunch is passed.

First run can take 30-60 minutes if dependencies are missing.
"@ -ForegroundColor Cyan

$proceed = Read-Host "Continue? [y/N]"
if ($proceed -ne "y" -and $proceed -ne "Y") {
    Write-Host "Cancelled." -ForegroundColor Yellow
    exit 0
}

& "$scriptDir\bootstrap-and-run.ps1" -Config $Config -SkipDeps:$SkipDeps -SkipBuild:$SkipBuild -NoLaunch:$NoLaunch -QtPath $QtPath -RepoRoot $repoRoot

if ($LASTEXITCODE -ne 0) {
    Write-Host ""
    Write-Host "Deployment failed. Press any key to exit..." -ForegroundColor Red
    $null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")
    exit $LASTEXITCODE
}
