@echo off
REM Simple batch wrapper to launch PowerShell bootstrap script
REM This allows users to double-click from Windows Explorer

setlocal enabledelayedexpansion

REM Get the directory where this batch file is located
set "SCRIPT_DIR=%~dp0"
set "REPO_ROOT=%SCRIPT_DIR%.."

REM Launch PowerShell with the bootstrap script
powershell -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT_DIR%run.ps1"

REM Pause if there was an error (exit code != 0)
if not errorlevel 0 (
    echo.
    echo Press any key to exit...
    pause > nul
)
