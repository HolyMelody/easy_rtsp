# run_with_monitor.ps1
# 后台启动 monitor_rtsp_analyzer.ps1，然后前台启动 RTSPAnalyzer.exe
# exe 退出后自动停止监控，把 csv 留下来供事后分析
#
# 用法:
#   .\run_with_monitor.bat              # 默认 Debug 版本
#   .\run_with_monitor.bat release      # 显式用 Release 版本
#   .\run_with_monitor.bat path\to\xxx.exe   # 指定 exe 路径

param(
    [string]$ExeArg = ""
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$projectRoot = Split-Path -Parent $scriptDir
$monitorScript = Join-Path $scriptDir "monitor_rtsp_analyzer.ps1"

# 解析 exe 路径
$releaseExe = Join-Path $projectRoot "build\bin\Release\RTSPAnalyzer.exe"
$debugExe = Join-Path $projectRoot "build\bin\Debug\RTSPAnalyzer.exe"
$exePath = $null

if ([string]::IsNullOrWhiteSpace($ExeArg)) {
    if (Test-Path $debugExe) {
        $exePath = $debugExe
    } elseif (Test-Path $releaseExe) {
        $exePath = $releaseExe
        Write-Host "[INFO] Debug 版本不存在，使用 Release 版本" -ForegroundColor Yellow
    }
} elseif ($ExeArg -eq "debug") {
    $exePath = $debugExe
} elseif ($ExeArg -eq "release") {
    $exePath = $releaseExe
} else {
    $exePath = $ExeArg
}

if (-not $exePath -or -not (Test-Path $exePath)) {
    Write-Host "[ERROR] 找不到 RTSPAnalyzer.exe" -ForegroundColor Red
    Write-Host "  尝试过: $releaseExe" -ForegroundColor Red
    Write-Host "  尝试过: $debugExe" -ForegroundColor Red
    Write-Host "  参数: $ExeArg" -ForegroundColor Red
    exit 1
}

if (-not (Test-Path $monitorScript)) {
    Write-Host "[ERROR] 找不到监控脚本: $monitorScript" -ForegroundColor Red
    exit 1
}

Write-Host "[INFO] 启动监控（后台）..." -ForegroundColor Cyan
Write-Host "[INFO] 监控脚本: $monitorScript" -ForegroundColor Cyan
Write-Host "[INFO] 数据写入: $(Join-Path $scriptDir 'monitor_log.csv')" -ForegroundColor Cyan

# 启动监控为隐藏的子进程
$monitorProc = Start-Process powershell.exe `
    -ArgumentList "-ExecutionPolicy", "Bypass", "-NoProfile", "-WindowStyle", "Hidden", "-File", "`"$monitorScript`"" `
    -WindowStyle Hidden `
    -PassThru

Start-Sleep -Seconds 2  # 给监控脚本时间初始化 CSV 表头

Write-Host ""
Write-Host "[INFO] 监控 PID=$($monitorProc.Id), 正在运行" -ForegroundColor Green
Write-Host "[INFO] 启动 RTSPAnalyzer: $exePath" -ForegroundColor Cyan
Write-Host "[INFO] exe 退出后会自动停止监控" -ForegroundColor Cyan
Write-Host ""

try {
    # 前台启动 exe 并等待退出
    $exeProc = Start-Process -FilePath $exePath -PassThru
    $exeProc.WaitForExit()
    Write-Host ""
    Write-Host "[INFO] RTSPAnalyzer 已退出 (ExitCode=$($exeProc.ExitCode))" -ForegroundColor Green
}
finally {
    # 无论 exe 怎么退出（正常/崩溃/强杀），都停止监控
    Write-Host "[INFO] 停止监控..." -ForegroundColor Cyan
    if ($monitorProc -and -not $monitorProc.HasExited) {
        try {
            Stop-Process -Id $monitorProc.Id -Force -ErrorAction SilentlyContinue
        } catch {}
    }
    Write-Host "[INFO] 监控数据已保存到: $(Join-Path $scriptDir 'monitor_log.csv')" -ForegroundColor Green
    Write-Host "[INFO] 如出现卡顿，请把这个 csv 发出来分析" -ForegroundColor Yellow
}
