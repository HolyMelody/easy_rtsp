#!/usr/bin/env pwsh
<#
.SYNOPSIS
    One-click setup and launch for RTSP Analyzer
    - Checks/installs all dependencies (Qt6, Wireshark, MSVC, CMake)
    - Compiles project
    - Launches RTSPAnalyzer.exe

.USAGE
    .\scripts\bootstrap-and-run.ps1 [-SkipDeps] [-SkipBuild] [-Config Debug|Release]

.PARAMETERS
    -SkipDeps       Skip dependency checks (use if already installed)
    -SkipBuild      Skip compilation (use pre-built binaries)
    -Config         Build configuration: Debug or Release (default: Debug)
    -RepoRoot       Project root path (default: auto-detected)
#>

param(
    [switch]$SkipDeps = $false,
    [switch]$SkipBuild = $false,
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSCommandPath))
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

Set-Location $RepoRoot

# ============================================================================
# Color Output & Logging
# ============================================================================
function Write-Success { Write-Host "✓ $args" -ForegroundColor Green }
function Write-Error-Custom { Write-Host "✗ $args" -ForegroundColor Red }
function Write-Info { Write-Host "ℹ $args" -ForegroundColor Cyan }
function Write-Header { Write-Host "`n=== $args ===" -ForegroundColor Yellow }

# ============================================================================
# Environment Setup
# ============================================================================
$DEPS_ROOT = "$env:LOCALAPPDATA\RTSP_Analyzer_Deps"
$QT_VERSION = "6.11.0"
$QT_MSVC = "msvc2022_64"
$QT_PATH = "E:/QT/$QT_VERSION/$QT_MSVC"
$QT_DOWNLOAD_URL = "https://download.qt.io/official_releases/qt/6.11/$QT_VERSION/single/qt-unified-windows-x86_64-online.exe"
$WIRESHARK_VERSION = "4.2.2"
$WIRESHARK_URL = "https://www.wireshark.org/download/win64/Wireshark-win64-$WIRESHARK_VERSION.exe"
$CMAKE_MIN_VERSION = "3.23"

# ============================================================================
# Dependency Checkers
# ============================================================================
function Test-CMakeInstalled {
    try {
        $version = cmake --version 2>$null | Select-Object -First 1
        if ($version -match '(\d+\.\d+\.\d+)') {
            Write-Success "CMake found: $($matches[1])"
            return $true
        }
    } catch {}
    return $false
}

function Test-MSVCInstalled {
    $vsPath = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC"
    if (Test-Path $vsPath) {
        Write-Success "MSVC 2022 found"
        return $true
    }
    return $false
}

function Test-QtInstalled {
    # Check multiple possible locations
    $possiblePaths = @(
        "$QT_PATH\bin\qmake.exe",
        "E:/QT/6.11.0/msvc2022_64/bin/qmake.exe",
        "E:/Qt/6.11.0/msvc2022_64/bin/qmake.exe",
        "D:/QT/6.11.0/msvc2022_64/bin/qmake.exe",
        "$env:QT_PATH/bin/qmake.exe"
    )

    foreach ($path in $possiblePaths) {
        if (Test-Path $path) {
            Write-Success "Qt $QT_VERSION found at $(Split-Path -Parent (Split-Path -Parent $path))"
            return $true
        }
    }
    return $false
}

function Test-WiresharkInstalled {
    $wsPath = "C:\Program Files\Wireshark"
    if ((Test-Path "$wsPath\tshark.exe") -or (Get-Command tshark -ErrorAction SilentlyContinue)) {
        Write-Success "Wireshark/TShark found"
        return $true
    }
    return $false
}

function Test-VisualStudioRuntimeInstalled {
    try {
        $reg = Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\VisualStudio\14.0" -ErrorAction SilentlyContinue
        if ($reg) {
            Write-Success "Visual Studio Runtime found"
            return $true
        }
    } catch {}
    return $false
}

# ============================================================================
# Dependency Installers
# ============================================================================
function Install-CMake {
    Write-Header "Installing CMake $CMAKE_MIN_VERSION"
    $installerPath = "$DEPS_ROOT\cmake-installer.msi"

    New-Item -ItemType Directory -Path $DEPS_ROOT -Force | Out-Null

    Write-Info "Downloading CMake..."
    $cmakeUrl = "https://github.com/Kitware/CMake/releases/download/v3.29.0/cmake-3.29.0-windows-x86_64.msi"

    try {
        Invoke-WebRequest -Uri $cmakeUrl -OutFile $installerPath -UseBasicParsing
        Write-Info "Installing CMake..."
        Start-Process -FilePath "msiexec.exe" -ArgumentList "/i `"$installerPath`" /quiet /norestart" -Wait

        # Add to PATH for this session
        $env:PATH = "C:\Program Files\CMake\bin;$env:PATH"
        Write-Success "CMake installed"
    } catch {
        Write-Error-Custom "Failed to install CMake: $_"
        return $false
    }
}

function Install-MSVC {
    Write-Header "Installing MSVC 2022"
    $vsInstallerUrl = "https://aka.ms/vs/17/release/vs_BuildTools.exe"
    $installerPath = "$DEPS_ROOT\vs_installer.exe"

    Write-Info "Downloading Visual Studio Build Tools..."
    try {
        Invoke-WebRequest -Uri $vsInstallerUrl -OutFile $installerPath -UseBasicParsing

        Write-Info "Installing MSVC (this may take 10+ minutes)..."
        Start-Process -FilePath $installerPath -ArgumentList `
            "--wait --passive --norestart " + `
            "--add Microsoft.VisualStudio.Workload.NativeDesktop " + `
            "--add Microsoft.VisualStudio.Component.VC.Tools.x86.x64" `
            -Wait

        Write-Success "MSVC 2022 installed"
    } catch {
        Write-Error-Custom "Failed to install MSVC: $_"
        Write-Info "Please install manually from: $vsInstallerUrl"
        return $false
    }
}

function Install-Qt {
    Write-Header "Installing Qt $QT_VERSION"

    # Check if user already has Qt installed at custom location
    Write-Info "Checking for existing Qt installations..."
    $customPath = Read-Host "Enter Qt 6.11.0 (msvc2022_64) path, or press Enter to download installer [E:\QT\6.11.0\msvc2022_64]"

    if ($customPath -and (Test-Path "$customPath\bin\qmake.exe")) {
        $script:QT_PATH = $customPath
        $env:QT_PATH = $customPath
        Write-Success "Using Qt from: $customPath"
        return $true
    }

    Write-Info "Opening Qt Online Installer..."
    Write-Info "Please follow these steps:"
    Write-Info "  1. Click 'Custom Installation'"
    Write-Info "  2. Select Qt 6.11.0"
    Write-Info "  3. Select 'MSVC 2022 64-bit'"
    Write-Info "  4. Keep install path as: E:\QT"
    Write-Info "  5. Complete the installation"

    $installerPath = "$DEPS_ROOT\qt-installer.exe"

    try {
        Write-Info "Downloading Qt Online Installer..."
        Invoke-WebRequest -Uri $QT_DOWNLOAD_URL -OutFile $installerPath -UseBasicParsing
        Start-Process -FilePath $installerPath

        Write-Info "Waiting for installation to complete..."
        Read-Host "Press Enter when Qt installation is finished"

        if (Test-QtInstalled) {
            Write-Success "Qt installation verified"
            $env:QT_PATH = $QT_PATH
            return $true
        } else {
            Write-Error-Custom "Qt installation not found"
            $userPath = Read-Host "Please enter the full path to your Qt installation"
            if ($userPath -and (Test-Path "$userPath\bin\qmake.exe")) {
                $script:QT_PATH = $userPath
                $env:QT_PATH = $userPath
                Write-Success "Using Qt from: $userPath"
                return $true
            }
            return $false
        }
    } catch {
        Write-Error-Custom "Failed to install Qt: $_"
        return $false
    }
}

function Install-Wireshark {
    Write-Header "Installing Wireshark $WIRESHARK_VERSION"
    $installerPath = "$DEPS_ROOT\wireshark-installer.exe"

    New-Item -ItemType Directory -Path $DEPS_ROOT -Force | Out-Null

    Write-Info "Downloading Wireshark..."
    try {
        Invoke-WebRequest -Uri $WIRESHARK_URL -OutFile $installerPath -UseBasicParsing

        Write-Info "Installing Wireshark (silent install)..."
        Start-Process -FilePath $installerPath -ArgumentList `
            "/S /D=C:\Program Files\Wireshark" `
            -Wait

        # Add to PATH
        $env:PATH = "C:\Program Files\Wireshark;$env:PATH"

        Write-Success "Wireshark installed"
    } catch {
        Write-Error-Custom "Failed to install Wireshark: $_"
        return $false
    }
}

# ============================================================================
# Dependency Resolution
# ============================================================================
function Resolve-Dependencies {
    if ($SkipDeps) {
        Write-Info "Skipping dependency checks"
        return
    }

    Write-Header "Checking Dependencies"

    $missingDeps = @()

    if (-not (Test-CMakeInstalled)) {
        $missingDeps += "CMake"
        if (-not (Install-CMake)) { exit 1 }
    }

    if (-not (Test-MSVCInstalled)) {
        $missingDeps += "MSVC 2022"
        if (-not (Install-MSVC)) { exit 1 }
    }

    if (-not (Test-QtInstalled)) {
        $missingDeps += "Qt $QT_VERSION"
        if (-not (Install-Qt)) { exit 1 }
    }

    if (-not (Test-WiresharkInstalled)) {
        $missingDeps += "Wireshark"
        if (-not (Install-Wireshark)) { exit 1 }
    }

    if ($missingDeps) {
        Write-Header "Dependency Installation Summary"
        Write-Info "Installed: $($missingDeps -join ', ')"
    }

    Write-Success "All dependencies ready"
}

# ============================================================================
# Build Process
# ============================================================================
function Invoke-Build {
    if ($SkipBuild) {
        Write-Info "Skipping build (using existing binaries)"
        return
    }

    Write-Header "Building Project (Config: $Config)"

    $buildDir = "build"

    # Clean old build
    if (Test-Path $buildDir) {
        Write-Info "Cleaning old build..."
        Remove-Item -Recurse -Force $buildDir | Out-Null
    }

    # Set Qt environment for CMake
    if (Test-Path "$QT_PATH\bin\qmake.exe") {
        $env:QT_PATH = $QT_PATH
        Write-Info "Setting QT_PATH=$QT_PATH"
    }

    # Configure
    Write-Info "Configuring CMake..."
    $cmakeCmd = "cmake -B $buildDir -DCMAKE_BUILD_TYPE=$Config -G `"Visual Studio 17 2022`""

    Invoke-Expression $cmakeCmd
    if ($LASTEXITCODE -ne 0) {
        Write-Error-Custom "CMake configuration failed"
        exit 1
    }

    # Build
    Write-Info "Compiling (this may take 5-10 minutes)..."
    cmake --build $buildDir --config $Config --parallel 4

    if ($LASTEXITCODE -ne 0) {
        Write-Error-Custom "Build failed"
        exit 1
    }

    Write-Success "Build completed"
}

# ============================================================================
# Verification
# ============================================================================
function Verify-Build {
    $exePath = "build\bin\$Config\RTSPAnalyzer.exe"

    if (-not (Test-Path $exePath)) {
        Write-Error-Custom "RTSPAnalyzer.exe not found at: $exePath"
        exit 1
    }

    Write-Success "RTSPAnalyzer.exe verified at: $exePath"
    return $exePath
}

# ============================================================================
# Launch Application
# ============================================================================
function Start-Application {
    param([string]$ExePath)

    Write-Header "Launching RTSPAnalyzer"

    # Set PATH for runtime dependencies
    $env:PATH = "C:\Program Files\Wireshark;$env:PATH"

    # Change to bin directory
    Push-Location (Split-Path $ExePath)

    Write-Info "Starting $ExePath..."
    Start-Process -FilePath $ExePath

    Write-Success "Application launched!"
    Write-Info "If the app doesn't start, check logs in: $RepoRoot\logs"

    Pop-Location
}

# ============================================================================
# Main Execution
# ============================================================================
function Main {
    Write-Header "RTSP Analyzer Bootstrap"
    Write-Info "Repository: $RepoRoot"
    Write-Info "Config: $Config"

    try {
        Resolve-Dependencies
        Invoke-Build
        $exePath = Verify-Build
        Start-Application $exePath
    } catch {
        Write-Error-Custom "Bootstrap failed: $_"
        exit 1
    }
}

Main
