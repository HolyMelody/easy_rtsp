#!/usr/bin/env powershell
<#
.SYNOPSIS
    Create desktop shortcuts for RTSP Analyzer
#>

param(
    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSCommandPath))
)

$ErrorActionPreference = "Stop"

Write-Host "Creating shortcuts..." -ForegroundColor Cyan

# PowerShell shortcut
$shortcutPath = "$env:USERPROFILE\Desktop\RTSP-Analyzer.lnk"
$targetPath = "powershell.exe"
$arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$RepoRoot\scripts\run.ps1`""
$workingDir = "$RepoRoot\scripts"

$WshShell = New-Object -ComObject WScript.Shell
$shortcut = $WshShell.CreateShortCut($shortcutPath)
$shortcut.TargetPath = $targetPath
$shortcut.Arguments = $arguments
$shortcut.WorkingDirectory = $workingDir
$shortcut.IconLocation = "$env:SystemRoot\System32\shell32.dll,47"
$shortcut.Save()

Write-Host "✓ Shortcut created: $shortcutPath" -ForegroundColor Green

# Also create in Start Menu
$startMenuPath = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs"
$startShortcut = "$startMenuPath\RTSP-Analyzer.lnk"

if (Test-Path $startMenuPath) {
    Copy-Item -Path $shortcutPath -Destination $startShortcut -Force
    Write-Host "✓ Start Menu shortcut created" -ForegroundColor Green
}

Write-Host "`nYou can now launch from:" -ForegroundColor Yellow
Write-Host "  • Desktop shortcut: RTSP-Analyzer.lnk" -ForegroundColor Yellow
Write-Host "  • Or run: powershell $RepoRoot\scripts\run.ps1" -ForegroundColor Yellow
