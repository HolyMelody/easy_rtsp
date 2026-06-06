# RTSPAnalyzer resource monitor
# Usage:
#   1. Open PowerShell as Administrator if needed.
#   2. Change to this directory.
#   3. Run `./monitor_rtsp_analyzer.ps1`.
#   4. Start RTSPAnalyzer.exe in another terminal.
#   5. Press Ctrl+C to stop and inspect monitor_log.csv.
#
# Metrics:
#   - WorkingSet64: physical memory in use
#   - PrivateMemorySize64: private virtual memory
#   - Threads.Count
#   - HandleCount
#   - Available MBytes
#   - % Committed Bytes In Use


$ErrorActionPreference = "Continue"
$logFile = Join-Path $PSScriptRoot "monitor_log.csv"
$processName = "RTSPAnalyzer"

# CSV header
"Timestamp,ProcExists,WorkingSetMB,PrivateMB,VirtualMB,Threads,Handles,GdiObjects,UserObjects,SysAvailMB,SysCommitPct" | Out-File -FilePath $logFile -Encoding utf8

Write-Host "[INFO] Monitor started. Output: $logFile" -ForegroundColor Green
Write-Host "[INFO] Start RTSPAnalyzer now. Sampling every 5 seconds." -ForegroundColor Yellow
Write-Host "[INFO] Press Ctrl+C after a stall and inspect monitor_log.csv." -ForegroundColor Yellow
Write-Host ""

# Load GDI/User object counter API.
$signature = @"
[DllImport("user32.dll")]
public static extern uint GetGuiResources(IntPtr hProcess, uint uiFlags);
"@
$gdiType = Add-Type -MemberDefinition $signature -Name "Win32GuiRes" -Namespace Win32 -PassThru -ErrorAction SilentlyContinue

while ($true) {
    $timestamp = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    $proc = Get-Process -Name $processName -ErrorAction SilentlyContinue | Select-Object -First 1

    # System-level metrics.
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
        Write-Host "[$timestamp] RTSPAnalyzer is not running. SysAvail=$availMB MB"
    }

    $line | Out-File -FilePath $logFile -Encoding utf8 -Append
    Start-Sleep -Seconds 5
}
