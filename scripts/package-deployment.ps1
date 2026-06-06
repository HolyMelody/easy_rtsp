#!/usr/bin/env powershell
<#
.SYNOPSIS
    Creates a portable source deployment zip for another Windows machine.

.DESCRIPTION
    The package contains repository source, docs, scripts, and a root-level
    Start-EasyPlayer.ps1 launcher. Generated build output and git metadata are
    excluded so the target machine builds from a clean workspace.
#>

param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [string]$RepoRoot = (Split-Path -Parent (Split-Path -Parent $PSCommandPath)),
    [string]$OutputDir = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSCommandPath)) "artifacts\deploy"),
    [switch]$IncludeBuildOutput = $false
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "Continue"

$packageName = "EasyPlayer-RTSP-Win-deploy-$Config"
$stageRoot = Join-Path $OutputDir "_stage"
$stageDir = Join-Path $stageRoot $packageName
$zipPath = Join-Path $OutputDir "$packageName.zip"

function Write-Step {
    param([string]$Message, [int]$Percent)
    Write-Progress -Id 1 -Activity "Packaging EasyPlayer deployment" -Status $Message -PercentComplete $Percent
    Write-Host "[..] $Message" -ForegroundColor Cyan
}

function Copy-RepoItem {
    param(
        [string]$Source,
        [string]$Destination
    )

    if (Test-Path $Source -PathType Container) {
        Copy-Item -Path $Source -Destination $Destination -Recurse -Force
    } elseif (Test-Path $Source -PathType Leaf) {
        $parent = Split-Path -Parent $Destination
        if ($parent) {
            New-Item -ItemType Directory -Path $parent -Force | Out-Null
        }
        Copy-Item -Path $Source -Destination $Destination -Force
    }
}

function Remove-PackageBuildResidue {
    $directoryPatterns = @("*_autogen", "*.dir", "CMakeFiles", ".vs")
    foreach ($pattern in $directoryPatterns) {
        $directories = @(Get-ChildItem -Path $stageDir -Recurse -Force -Directory -Filter $pattern -ErrorAction SilentlyContinue)
        foreach ($directory in $directories) {
            Remove-Item -LiteralPath $directory.FullName -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

function New-RootLauncher {
    $launcher = @'
#!/usr/bin/env powershell
param(
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [switch]$SkipDeps,
    [switch]$SkipBuild,
    [switch]$NoLaunch,
    [string]$QtPath = $env:QT_PATH
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSCommandPath
& "$root\scripts\bootstrap-and-run.ps1" -Config $Config -SkipDeps:$SkipDeps -SkipBuild:$SkipBuild -NoLaunch:$NoLaunch -QtPath $QtPath -RepoRoot $root
if ($LASTEXITCODE -ne 0) {
    Write-Host ""
    Write-Host "Deployment failed. Press any key to exit..." -ForegroundColor Red
    $null = $Host.UI.RawUI.ReadKey("NoEcho,IncludeKeyDown")
    exit $LASTEXITCODE
}
'@
    Set-Content -Path (Join-Path $stageDir "Start-EasyPlayer.ps1") -Value $launcher -Encoding ASCII
}

Set-Location $RepoRoot
New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
if (Test-Path $stageRoot) {
    Remove-Item -Path $stageRoot -Recurse -Force
}
if (Test-Path $zipPath) {
    Remove-Item -Path $zipPath -Force
}
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null

Write-Step "Collecting repository files" 10
$includeItems = @(
    ".githooks",
    ".github",
    ".gitignore",
    "AGENTS.md",
    "CMakeLists.txt",
    "README.md",
    "RTSPAnalyzer",
    "RTSPProbe",
    "docs_cowokr",
    "scripts",
    "functional_test_analyzer.cpp",
    "test_compile_sync_analyzer.cpp",
    "test_sync_analyzer.cpp"
)

foreach ($itemName in $includeItems) {
    $source = Join-Path $RepoRoot $itemName
    if (Test-Path -LiteralPath $source) {
        Copy-RepoItem -Source $source -Destination (Join-Path $stageDir $itemName)
    }
}

Write-Step "Adding deployment artifacts" 45
New-Item -ItemType Directory -Path (Join-Path $stageDir "artifacts") -Force | Out-Null
Copy-RepoItem -Source (Join-Path $RepoRoot "artifacts\README.md") -Destination (Join-Path $stageDir "artifacts\README.md")
New-RootLauncher

if ($IncludeBuildOutput) {
    $binDir = Join-Path $RepoRoot "build\bin\$Config"
    if (-not (Test-Path $binDir)) {
        throw "Build output not found: $binDir. Build first or omit -IncludeBuildOutput."
    }
    Copy-RepoItem -Source $binDir -Destination (Join-Path $stageDir "prebuilt\bin\$Config")
}

Write-Step "Removing generated and transient files from package" 65
Remove-PackageBuildResidue

Write-Step "Creating zip archive" 85
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -Force

Write-Step "Package complete" 100
Write-Progress -Id 1 -Activity "Packaging EasyPlayer deployment" -Completed
Write-Host "[OK] Deployment package: $zipPath" -ForegroundColor Green
