# RTSP-Analyzer 后端调试总结 (2026-04-27)

## 1. 遇到的核心问题 (Symptoms)
- **网页数据全为 0**：PPS, Mbps, Jitter, Loss 始终显示为 0，尽管 RTSP 流正常且后端已启动。
- **后端服务不稳定**：观察到 `QThread: Destroyed while thread '' is still running` 错误，导致程序频繁崩溃或 TShark 进程僵死。
- **抓包进程意外退出**：TShark 进程启动后立即退出，错误码为 1。
- **自动检测网卡失败**：在某些本地化系统（如中文 Windows）上无法正确匹配网卡名称。

## 2. 尝试的方法 (Attempts)
- **修改 TShark 参数**：最初尝试通过添加 `-l` (line-buffered) 和移除 `-V` 来优化性能，但未解决字段名无效导致的退出。
- **异步停止 TShark**：曾尝试在 `stopCapture` 中不等待直接 `terminate`，导致对象销毁时线程仍在运行。
- **多次调用统计函数**：在同一个定时器周期内多次调用 `currentSummary()`，导致数据计数器被提前清零。
- **Python 模拟器逻辑错误**：测试脚本中的短路逻辑导致心跳包未发送，socket 提前关闭触发 TShark 被杀。

## 3. 正确的解决方法 (Correct Solutions)

### A. 线程生命周期管理 (Threading Fix)
- **同步析构**：在 `TSharkProcess` 析构函数中显式调用 `quit()` 和 `wait()`，确保子线程在父对象销毁前完全停止。
- **同步停止捕获**：将 `stopCapture()` 改为同步等待（`waitForFinished`），确保旧的 TShark 进程完全释放后才启动新进程。

### B. TShark 字段校验与兼容性 (TShark Compatibility)
- **移除无效字段**：移除了 `rtcp.ssrc.cumulative_lost` 等在当前 TShark 版本中不支持的字段名，防止进程报错退出。
- **强制协议解码**：使用 `-d tcp.port==554,rtsp` 确保非标准端口也能正确解析 RTSP/RTP 协议。

### C. 统计数据一致性 (Data Consistency)
- **摘要缓存机制**：在 `ProbeControlCenter` 中引入 `cachedSummaries`。在每个定时器周期只调用一次 `ctx->currentSummary()`，将结果同时用于 TCP 推送和 HTML 报告生成，解决了 PPS 计数器被二次重置导致显示为 0 的 bug。

### D. 网络适配器检测优化 (Network Detection)
- **子网匹配 + 描述匹配**：优先通过 RTSP IP 的子网段锁定物理网卡，再通过 TShark `-D` 输出的描述信息进行模糊匹配，增强了在本地化 Windows 环境下的兼容性。

## 4. 当前状态 (Final Status)
- **PPS/BPS 正常跳动**：网页端实时显示约 1000+ PPS。
- **系统运行稳定**：修复了所有已知的线程崩溃和进程僵死问题。
- **前端联调就绪**：后端已稳定监听 9999 (命令)、9998 (数据推) 和 8080 (报告) 端口。
