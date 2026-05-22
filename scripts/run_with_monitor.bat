@echo off
REM 双击启动: 后台跑监控 + 前台跑 RTSPAnalyzer.exe，exe 退出后自动停止监控
REM 监控数据写在: scripts\monitor_log.csv
REM
REM 默认启动 build\bin\Release\RTSPAnalyzer.exe，如果不存在则用 Debug 版本
REM 想强制使用 Debug 版本: 启动时拖 Debug 下的 exe 到此 bat 上，或参数传 debug

cd /d "%~dp0"
powershell -ExecutionPolicy Bypass -NoProfile -File "%~dp0run_with_monitor.ps1" %*
if errorlevel 1 (
    echo.
    echo [ERROR] Launcher failed. See message above.
    pause
)
