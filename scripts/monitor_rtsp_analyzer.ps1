# RTSPAnalyzer 资源监控脚本
# 用法:
#   1. 以管理员身份打开 PowerShell
#   2. cd 到本目录
#   3. .\monitor_rtsp_analyzer.ps1
#   4. 然后再启动 RTSPAnalyzer.exe
#   5. 等卡顿后 Ctrl+C 停止, 查看 monitor_log.csv
#
# 监控字段:
#   - 工作集 (WorkingSet64): 实际占用物理内存
#   - 私有内存 (PrivateMemorySize64): 提交给该进程的虚拟内存 - native 泄漏看这个
#   - 线程数 (Threads.Count)
#   - 句柄数 (HandleCount) - 内核句柄泄漏看这个
#   - 系统可用内存 (Available MBytes) - 整机内存压力
#   - 系统提交内存百分比 - 接近 100% = swap 风暴

$ErrorActionPreference = "Continue"
$logFile = Join-Path $PSScriptRoot "monitor_log.csv"
$processName = "RTSPAnalyzer"

# CSV 表头
"Timestamp,ProcExists,WorkingSetMB,PrivateMB,VirtualMB,Threads,Handles,GdiObjects,UserObjects,SysAvailMB,SysCommitPct" | Out-File -FilePath $logFile -Encoding utf8

Write-Host "[INFO] 监控启动，输出到 $logFile" -ForegroundColor Green
Write-Host "[INFO] 现在请启动 RTSPAnalyzer，监控每 5 秒采样一次" -ForegroundColor Yellow
Write-Host "[INFO] 出现卡顿后按 Ctrl+C 停止，把 monitor_log.csv 发给我" -ForegroundColor Yellow
Write-Host ""

# 加载 GDI/User 对象计数 API
$signature = @"
[DllImport("user32.dll")]
public static extern uint GetGuiResources(IntPtr hProcess, uint uiFlags);
"@
$gdiType = Add-Type -MemberDefinition $signature -Name "Win32GuiRes" -Namespace Win32 -PassThru -ErrorAction SilentlyContinue

while ($true) {
    $timestamp = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    $proc = Get-Process -Name $processName -ErrorAction SilentlyContinue | Select-Object -First 1

    # 系统级指标
    $sysMem = Get-Counter '\Memory\Available MBytes' -ErrorAction SilentlyContinue
    $sysCommit = Get-Counter '\Memory\% Committed Bytes In Use' -ErrorAction SilentlyContinue
    $availMB = if ($sysMem) { [int]$sysMem.CounterSamples[0].CookedValue } else { -1 }
    $commitPct = if ($sysCommit) { [math]::Round($sysCommit.CounterSamples[0].CookedValue, 1) } else { -1 }

    if ($proc) {
        $wsMB = [math]::Round($proc.WorkingSet64 / 1MB, 1)
        $privMB = [math]::Round($proc.PrivateMemorySize64 / 1MB, 1)
        $virtMB = [math]::Round($proc.VirtualMemorySize64 / 1MB, 1)
        $threads = $proc.Threads.Count
        $handles = $proc.HandleCount

        $gdi = -1
        $user = -1
        if ($gdiType) {
            try {
                $gdi = [Win32.Win32GuiRes]::GetGuiResources($proc.Handle, 0)  # GR_GDIOBJECTS
                $user = [Win32.Win32GuiRes]::GetGuiResources($proc.Handle, 1) # GR_USEROBJECTS
            } catch {}
        }

        $line = "$timestamp,1,$wsMB,$privMB,$virtMB,$threads,$handles,$gdi,$user,$availMB,$commitPct"
        Write-Host "[$timestamp] WS=$wsMB MB  Priv=$privMB MB  Threads=$threads  Handles=$handles  GDI=$gdi  SysAvail=$availMB MB  Commit=$commitPct%"
    } else {
        $line = "$timestamp,0,,,,,,,,$availMB,$commitPct"
        Write-Host "[$timestamp] RTSPAnalyzer 进程未运行  SysAvail=$availMB MB"
    }

    $line | Out-File -FilePath $logFile -Encoding utf8 -Append
    Start-Sleep -Seconds 5
}
