#!/usr/bin/env pwsh
# Quick-start wrapper for Windows users who just want to click and run

param(
    [string]$Config = "Debug"
)

$scriptDir = Split-Path -Parent $PSCommandPath
$repoRoot = Split-Path -Parent $scriptDir

# Show banner
Clear-Host
Write-Host @"
╔════════════════════════════════════════════════════════════╗
║         RTSP Analyzer - One-Click Setup & Launch          ║
╚════════════════════════════════════════════════════════════╝

This script will:
  1. Check your system for required dependencies
  2. Download/install missing tools (Qt, Wireshark, CMake, MSVC)
  3. Compile the project
  4. Launch RTSPAnalyzer.exe

Estimated time:
  - First run: 30-60 min (includes dependency setup)
  - Subsequent runs: 2-5 min (just compilation)

"@ -ForegroundColor Cyan

$proceed = Read-Host "Continue? [y/n]"
if ($proceed -ne 'y' -and $proceed -ne 'Y') {
    Write-Host "Cancelled" -ForegroundColor Yellow
    exit 0
}

# Run bootstrap
& "$scriptDir\bootstrap-and-run.ps1" -Config $Config

# Keep window open on error
if ($LASTEXITCODE -ne 0) {
    Write-Host "`nPress any key to exit..." -ForegroundColor Red
    $null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")
}
