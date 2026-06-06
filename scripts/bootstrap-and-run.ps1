#!/usr/bin/env powershell
<#
.SYNOPSIS
    One-click dependency check, build, and launch flow for EasyPlayer RTSP Win.

.DESCRIPTION
    This script is the runtime entry used by the packaged deployment zip. It
    installs/checks dependencies where possible, configures the root CMake
    workspace, builds RTSPAnalyzer and RTSPProbe, then launches the Hub.

.USAGE
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts/bootstrap-and-run.ps1
    powershell -NoProfile -ExecutionPolicy Bypass -File scripts/bootstrap-and-run.ps1 -Config Release -NoLaunch
#>

param(
    [switch]$SkipDeps = $false,
    [switch]$SkipBuild = $false,
    [switch]$NoLaunch = $false,
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSCommandPath)),
    [string]$BuildDir = "build",
    [string]$QtPath = $env:QT_PATH
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "Continue"

$script:StageIndex = 0
$script:StageTotal = 6
$script:ResolvedQtPath = $null
$script:DepsRoot = Join-Path $env:LOCALAPPDATA "RTSP_Analyzer_Deps"
$script:WiresharkPath = "C:\Program Files\Wireshark"
$script:CMakeVersion = "3.29.0"
$script:WiresharkVersion = "4.2.2"
$script:QtVersion = "6.11.0"
$script:QtMsvc = "msvc2022_64"

function Write-Status {
    param(
        [ValidateSet("Info", "OK", "Warn", "Fail")]
        [string]$Type,
        [string]$Message
    )

    $colors = @{
        Info = "Cyan"
        OK = "Green"
        Warn = "Yellow"
        Fail = "Red"
    }
    $labels = @{
        Info = "[..]"
        OK = "[OK]"
        Warn = "[!!]"
        Fail = "[XX]"
    }

    Write-Host "$($labels[$Type]) $Message" -ForegroundColor $colors[$Type]
}

function Start-Stage {
    param([string]$Name)

    $script:StageIndex++
    Write-Progress -Id 1 -Activity "EasyPlayer deployment" -Status $Name -PercentComplete (($script:StageIndex - 1) * 100 / $script:StageTotal)
    Write-Host ""
    Write-Host ("=" * 72) -ForegroundColor DarkCyan
    Write-Host ("[{0}/{1}] {2}" -f $script:StageIndex, $script:StageTotal, $Name) -ForegroundColor Cyan
    Write-Host ("=" * 72) -ForegroundColor DarkCyan
}

function Complete-Stage {
    param([string]$Name)

    $percent = [Math]::Min(100, ($script:StageIndex * 100 / $script:StageTotal))
    Write-Progress -Id 1 -Activity "EasyPlayer deployment" -Status "$Name complete" -PercentComplete $percent
}

function Invoke-AnimatedCommand {
    param(
        [string]$Label,
        [scriptblock]$Command
    )

    $frames = @("|", "/", "-", "\")
    $job = Start-Job -ScriptBlock $Command
    $i = 0
    while ($job.State -eq "Running") {
        Write-Progress -Id 2 -ParentId 1 -Activity $Label -Status $frames[$i % $frames.Count] -PercentComplete -1
        Start-Sleep -Milliseconds 180
        $i++
    }

    Write-Progress -Id 2 -ParentId 1 -Activity $Label -Completed
    Receive-Job -Job $job -Wait
    $exitCode = $job.ChildJobs[0].JobStateInfo.Reason
    $state = $job.State
    Remove-Job -Job $job

    if ($state -ne "Completed") {
        throw "$Label failed: $exitCode"
    }
}

function Invoke-LoggedProcess {
    param(
        [string]$FilePath,
        [string[]]$Arguments,
        [string]$WorkingDirectory = $RepoRoot
    )

    Write-Status Info "$FilePath $($Arguments -join ' ')"
    $process = Start-Process -FilePath $FilePath -ArgumentList $Arguments -WorkingDirectory $WorkingDirectory -Wait -NoNewWindow -PassThru
    if ($process.ExitCode -ne 0) {
        throw "Command failed with exit code $($process.ExitCode): $FilePath"
    }
}

function Test-Admin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Find-VsWhere {
    $candidates = @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe",
        "$env:ProgramFiles\Microsoft Visual Studio\Installer\vswhere.exe"
    )

    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) {
            return $candidate
        }
    }
    return $null
}

function Find-MSVC {
    $vswhere = Find-VsWhere
    if ($vswhere) {
        $installation = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($LASTEXITCODE -eq 0 -and $installation) {
            return $installation
        }
    }

    $fallbacks = @(
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Professional\VC\Tools\MSVC",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Enterprise\VC\Tools\MSVC",
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC"
    )

    foreach ($path in $fallbacks) {
        if ($path -and (Test-Path $path)) {
            return $path
        }
    }
    return $null
}

function Find-QtPath {
    param([string]$PreferredPath)

    $candidates = @()
    if ($PreferredPath) { $candidates += $PreferredPath }
    if ($env:QT_PATH) { $candidates += $env:QT_PATH }
    if ($env:CMAKE_PREFIX_PATH) { $candidates += ($env:CMAKE_PREFIX_PATH -split ";" | Select-Object -First 1) }
    $candidates += @(
        "E:\QT\$script:QtVersion\$script:QtMsvc",
        "E:\Qt\$script:QtVersion\$script:QtMsvc",
        "D:\QT\$script:QtVersion\$script:QtMsvc",
        "D:\Qt\$script:QtVersion\$script:QtMsvc",
        "C:\Qt\$script:QtVersion\$script:QtMsvc"
    )

    foreach ($candidate in $candidates | Where-Object { $_ } | Select-Object -Unique) {
        $qmake = Join-Path $candidate "bin\qmake.exe"
        if (Test-Path $qmake) {
            return (Resolve-Path $candidate).Path
        }
    }
    return $null
}

function Test-CMake {
    $command = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $command) {
        return $false
    }
    $line = cmake --version 2>$null | Select-Object -First 1
    Write-Status OK "CMake detected: $line"
    return $true
}

function Test-Wireshark {
    $tshark = Get-Command tshark -ErrorAction SilentlyContinue
    if ($tshark) {
        Write-Status OK "TShark detected: $($tshark.Source)"
        return $true
    }

    $defaultTshark = Join-Path $script:WiresharkPath "tshark.exe"
    if (Test-Path $defaultTshark) {
        $env:PATH = "$script:WiresharkPath;$env:PATH"
        Write-Status OK "TShark detected: $defaultTshark"
        return $true
    }

    return $false
}

function Invoke-WingetInstall {
    param(
        [string]$PackageId,
        [string]$DisplayName,
        [switch]$RequiresAdmin
    )

    $winget = Get-Command winget -ErrorAction SilentlyContinue
    if (-not $winget) {
        Write-Status Warn "winget is unavailable. Install $DisplayName manually."
        return $false
    }

    if ($RequiresAdmin -and -not (Test-Admin)) {
        Write-Status Warn "$DisplayName install may require Administrator. Re-run PowerShell as Administrator if it fails."
    }

    Invoke-LoggedProcess -FilePath $winget.Source -Arguments @(
        "install",
        "--id", $PackageId,
        "--exact",
        "--silent",
        "--accept-package-agreements",
        "--accept-source-agreements"
    )
    return $true
}

function Install-CMake {
    if (Invoke-WingetInstall -PackageId "Kitware.CMake" -DisplayName "CMake") {
        $env:PATH = "C:\Program Files\CMake\bin;$env:PATH"
        return
    }

    New-Item -ItemType Directory -Path $script:DepsRoot -Force | Out-Null
    $installer = Join-Path $script:DepsRoot "cmake-$script:CMakeVersion-windows-x86_64.msi"
    $url = "https://github.com/Kitware/CMake/releases/download/v$script:CMakeVersion/cmake-$script:CMakeVersion-windows-x86_64.msi"
    Write-Status Info "Downloading CMake from $url"
    Invoke-WebRequest -Uri $url -OutFile $installer -UseBasicParsing
    Invoke-LoggedProcess -FilePath "msiexec.exe" -Arguments @("/i", $installer, "/quiet", "/norestart")
    $env:PATH = "C:\Program Files\CMake\bin;$env:PATH"
}

function Install-MSVC {
    if (Invoke-WingetInstall -PackageId "Microsoft.VisualStudio.2022.BuildTools" -DisplayName "Visual Studio 2022 Build Tools" -RequiresAdmin) {
        return
    }

    New-Item -ItemType Directory -Path $script:DepsRoot -Force | Out-Null
    $installer = Join-Path $script:DepsRoot "vs_BuildTools.exe"
    $url = "https://aka.ms/vs/17/release/vs_BuildTools.exe"
    Write-Status Info "Downloading Visual Studio Build Tools from $url"
    Invoke-WebRequest -Uri $url -OutFile $installer -UseBasicParsing
    Invoke-LoggedProcess -FilePath $installer -Arguments @(
        "--wait",
        "--passive",
        "--norestart",
        "--add", "Microsoft.VisualStudio.Workload.NativeDesktop",
        "--add", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
        "--add", "Microsoft.VisualStudio.Component.Windows11SDK.22621"
    )
}

function Install-Wireshark {
    if (Invoke-WingetInstall -PackageId "WiresharkFoundation.Wireshark" -DisplayName "Wireshark" -RequiresAdmin) {
        $env:PATH = "$script:WiresharkPath;$env:PATH"
        return
    }

    New-Item -ItemType Directory -Path $script:DepsRoot -Force | Out-Null
    $installer = Join-Path $script:DepsRoot "Wireshark-win64-$script:WiresharkVersion.exe"
    $url = "https://www.wireshark.org/download/win64/Wireshark-win64-$script:WiresharkVersion.exe"
    Write-Status Info "Downloading Wireshark from $url"
    Invoke-WebRequest -Uri $url -OutFile $installer -UseBasicParsing
    Invoke-LoggedProcess -FilePath $installer -Arguments @("/S", "/D=$script:WiresharkPath")
    $env:PATH = "$script:WiresharkPath;$env:PATH"
}

function Install-QtInteractive {
    New-Item -ItemType Directory -Path $script:DepsRoot -Force | Out-Null
    $installer = Join-Path $script:DepsRoot "qt-unified-windows-x64-online.exe"
    $url = "https://download.qt.io/official_releases/online_installers/qt-unified-windows-x64-online.exe"

    Write-Status Warn "Qt online installer is interactive. Select Qt $script:QtVersion > MSVC 2022 64-bit."
    Write-Status Warn "Recommended install root: E:\QT"
    Write-Status Info "Downloading Qt online installer from $url"
    Invoke-WebRequest -Uri $url -OutFile $installer -UseBasicParsing
    Start-Process -FilePath $installer -Wait

    $script:ResolvedQtPath = Find-QtPath -PreferredPath $QtPath
    if (-not $script:ResolvedQtPath) {
        $entered = Read-Host "Enter Qt $script:QtVersion $script:QtMsvc path, for example E:\QT\$script:QtVersion\$script:QtMsvc"
        $script:ResolvedQtPath = Find-QtPath -PreferredPath $entered
    }

    if (-not $script:ResolvedQtPath) {
        throw "Qt $script:QtVersion $script:QtMsvc was not found. Set QT_PATH and run again."
    }
}

function Resolve-Dependencies {
    Start-Stage "Check and install dependencies"

    if ($SkipDeps) {
        Write-Status Warn "Dependency checks skipped by -SkipDeps."
        $script:ResolvedQtPath = Find-QtPath -PreferredPath $QtPath
        Complete-Stage "Check and install dependencies"
        return
    }

    if (-not (Test-CMake)) {
        Write-Status Info "CMake missing. Installing..."
        Install-CMake
        if (-not (Test-CMake)) { throw "CMake install did not produce a usable cmake command." }
    }

    $msvc = Find-MSVC
    if ($msvc) {
        Write-Status OK "MSVC detected: $msvc"
    } else {
        Write-Status Info "MSVC Build Tools missing. Installing..."
        Install-MSVC
        $msvc = Find-MSVC
        if (-not $msvc) { throw "MSVC install was not detected. Reboot or install Visual Studio 2022 Build Tools manually." }
    }

    $script:ResolvedQtPath = Find-QtPath -PreferredPath $QtPath
    if ($script:ResolvedQtPath) {
        Write-Status OK "Qt detected: $script:ResolvedQtPath"
    } else {
        Install-QtInteractive
        Write-Status OK "Qt detected: $script:ResolvedQtPath"
    }

    if (-not (Test-Wireshark)) {
        Write-Status Info "Wireshark/TShark missing. Installing..."
        Install-Wireshark
        if (-not (Test-Wireshark)) { throw "Wireshark install did not produce a usable tshark command." }
    }

    Complete-Stage "Check and install dependencies"
}

function Configure-Workspace {
    Start-Stage "Configure CMake workspace"

    $script:ResolvedQtPath = Find-QtPath -PreferredPath $QtPath
    if (-not $script:ResolvedQtPath) {
        throw "Qt path is required before configuring CMake. Set QT_PATH or pass -QtPath."
    }

    $env:QT_PATH = $script:ResolvedQtPath
    $env:CMAKE_PREFIX_PATH = $script:ResolvedQtPath

    $buildPath = Join-Path $RepoRoot $BuildDir
    New-Item -ItemType Directory -Path $buildPath -Force | Out-Null

    Invoke-LoggedProcess -FilePath "cmake" -Arguments @(
        "-S", $RepoRoot,
        "-B", $buildPath,
        "-G", "Visual Studio 17 2022",
        "-A", "x64",
        "-DCMAKE_PREFIX_PATH=$script:ResolvedQtPath"
    )

    Complete-Stage "Configure CMake workspace"
}

function Invoke-ProjectBuild {
    Start-Stage "Build EasyPlayer executables"

    if ($SkipBuild) {
        Write-Status Warn "Build skipped by -SkipBuild."
        Complete-Stage "Build EasyPlayer executables"
        return
    }

    $buildPath = Join-Path $RepoRoot $BuildDir
    Invoke-LoggedProcess -FilePath "cmake" -Arguments @(
        "--build", $buildPath,
        "--config", $Config,
        "--parallel"
    )

    Complete-Stage "Build EasyPlayer executables"
}

function Test-BuildOutputs {
    Start-Stage "Verify build outputs"

    $binDir = Join-Path (Join-Path $RepoRoot $BuildDir) "bin\$Config"
    $analyzer = Join-Path $binDir "RTSPAnalyzer.exe"
    $probe = Join-Path $binDir "RTSPProbe.exe"

    if (-not (Test-Path $analyzer)) { throw "RTSPAnalyzer.exe not found: $analyzer" }
    if (-not (Test-Path $probe)) { throw "RTSPProbe.exe not found: $probe" }

    Write-Status OK "Hub executable: $analyzer"
    Write-Status OK "Probe executable: $probe"

    Complete-Stage "Verify build outputs"
    return @{
        BinDir = $binDir
        Analyzer = $analyzer
        Probe = $probe
    }
}

function Start-Product {
    param([hashtable]$Outputs)

    Start-Stage "Launch RTSPAnalyzer Hub"

    if ($NoLaunch) {
        Write-Status Warn "Launch skipped by -NoLaunch."
        Complete-Stage "Launch RTSPAnalyzer Hub"
        return
    }

    if (Test-Path $script:WiresharkPath) {
        $env:PATH = "$script:WiresharkPath;$env:PATH"
    }
    if ($script:ResolvedQtPath) {
        $env:PATH = "$(Join-Path $script:ResolvedQtPath 'bin');$env:PATH"
    }

    Start-Process -FilePath $Outputs.Analyzer -WorkingDirectory $Outputs.BinDir
    Write-Status OK "RTSPAnalyzer launched."

    Complete-Stage "Launch RTSPAnalyzer Hub"
}

function Show-Header {
    Clear-Host
    Write-Host @"
   ____ _____ ____  ____      _                _
  |  _ \_   _/ ___||  _ \    / \   _ __   ___ | |_   _ _______ _ __
  | |_) || | \___ \| |_) |  / _ \ | '_ \ / _ \| | | | |_  / _ \ '__|
  |  _ < | |  ___) |  __/  / ___ \| | | | (_) | | |_| |/ /  __/ |
  |_| \_\|_| |____/|_|    /_/   \_\_| |_|\___/|_|\__, /___\___|_|
                                                 |___/
"@ -ForegroundColor Cyan
    Write-Host "Repository: $RepoRoot" -ForegroundColor DarkGray
    Write-Host "Config:     $Config" -ForegroundColor DarkGray
    Write-Host "Build dir:  $BuildDir" -ForegroundColor DarkGray
}

function Main {
    Set-Location $RepoRoot
    Show-Header

    try {
        Resolve-Dependencies
        Configure-Workspace
        Invoke-ProjectBuild
        $outputs = Test-BuildOutputs
        Start-Product -Outputs $outputs
        Start-Stage "Deployment summary"
        Write-Status OK "Deployment flow completed."
        Write-Status Info "Output directory: $($outputs.BinDir)"
        Complete-Stage "Deployment summary"
        Write-Progress -Id 1 -Activity "EasyPlayer deployment" -Completed
    } catch {
        Write-Progress -Id 1 -Activity "EasyPlayer deployment" -Completed
        Write-Status Fail $_.Exception.Message
        exit 1
    }
}

Main
