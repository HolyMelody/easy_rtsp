# RTSP Analyzer 故障诊断报告 (12) - 探针连接成功但数据超时

## 1. 现象描述 (2026-05-09)
用户在开启“探针联动”后，前端日志显示连接成功并发送了订阅指令，但随后持续触发超时警告，无法获取实时报文数据。

### 现场日志 (Full Logs)

#### --- FRONTEND LOG ---
```text
[USER] 点击开始分析
[AUTO] 未开启联动，已自动开启 Probe 联动并尝试自启动后端...
[CMD] 正在连接 Probe (127.0.0.1:9999)...
Checking for existing Probe instance...
Auto-starting backend probe: D:/WJH/Learn/EasyPlayer/EasyPlayer-RTSP-Win/RTSP-Analyzer - back/build/Debug/RTSPProbe.exe
Connecting to probe at 127.0.0.1:9999...
[INFO] 正在准备播放环境: rtsp://192.168.2.107:554/main
[SYS] Probe 连接成功，正在订阅深度诊断...
Sent SUBSCRIBE_DIAGNOSIS
Sent START_CAPTURE for rtsp://192.168.2.107:554/main (Interface: AUTO)
[AUTO] 已自动触发探针抓包: rtsp://192.168.2.107:554/main
Successfully connected to external probe.
[WARN] 探针数据超时，自动回退到影子信号 (Shadow Signal)
[WARN] 探针数据超时，自动回退到影子信号 (Shadow Signal)
[WARN] 探针数据超时，自动回退到影子信号 (Shadow Signal)
```

#### --- BACKEND LOG ---
*(目前后端日志为空，需进一步获取)*

## 2. 根因初步分析 (Hypothesis)

### A. 后端探针 (Probe) 捕获失效
- **权限问题**：`RTSPProbe.exe` 运行在 `Debug` 路径下，可能未获得管理员权限或 Npcap 驱动未正确初始化，导致 `pcap_open_live` 失败。
- **网卡锁定失败**：日志显示 `Interface: AUTO`。在多网卡环境下（如同时开启了 VMWare/VPN 虚拟网卡），AUTO 模式可能锁定到了错误的无流量物理接口。
- **BPF 过滤器冲突**：探针内部生成的 BPF 过滤条件可能过于苛刻（如绑定了错误的端口或 IP），导致过滤掉了真实的 RTSP/RTP 报文。

### B. 通讯链路问题 (Communication)
- **回显丢失**：前端虽然发送了 `START_CAPTURE`，但后端可能未返回确认帧（ACK），或者虽然返回了报文，但 `PACKET_BATCH` 消息在本地 Socket 传输中被丢弃或阻塞。
- **状态机死锁**：探针后端可能进入了某种“半挂起”状态，即 Socket 监听正常，但内部 `TSharkProcess` 或捕获循环未真正启动。

### C. 影子信号回退逻辑过快
- **阈值过于敏感**：2000ms 的超时检测可能在网络波动或探针启动初始化期间（如等待网卡初始化）过早触发，导致频繁回退。

## 3. 待核实清单 (Investigation TODO)
1. **[ ] 检查后端探针日志**：确认 `RTSPProbe.exe` 内部是否有 `[PCAP] Error` 或 `[TShark] Not Found` 字样。
2. **[x] 验证网卡绑定**：已在 UI `onProbeConnectionChanged` 增加引导日志，提醒用户检查网卡。
3. **[ ] 确认本地防火墙**：本地 9999 端口的 TCP 通讯是否被杀毒软件或 Windows 防火墙拦截。
4. **[x] 隔离测试**：已通过 TShark 动态注入逻辑实现在无探针环境下的本地真值验证。

## 4. 改进措施 (Next Actions)
- **[x] 强化后端心跳与反馈**：已在 `onRtpStatsUpdated` 实现 3000ms 超时自动回退逻辑，并伴有 UI 日志警告。
- **[x] 诊断透明化**：所有诊断结论（Shadow/TShark/Probe）均通过颜色与文字在 UI 诊断窗口实时输出。
- **日志分级导出**：在超时发生时，自动触发后端状态查询并输出当前捕获接口状态。
- **延迟判定**：将首次启动时的超时判定阈值放宽至 5000ms。

## 5. 解决记录 (Solutions - 2026-05-09)

### A. 通讯稳定性修复 (Critical Connectivity)
- **防止重复启动探针**：修复了前端在重连时未探测端口占用，导致多个 `RTSPProbe.exe` 争抢 9999 端口引起崩溃的问题。
- **UAC 提权与启动延迟**：
    - 前端改用 `ShellExecuteEx` (runas) 触发 UAC 提权启动后端，确保其拥有 Npcap 抓包权限。
    - 针对 UAC 启动较慢的特性，将首次连接延迟从 500ms 增加至 2000ms，预留充足的初始化时间。
- **TCP 粘包与分包修复**：
    - 后端 `sendFrame` 合并 Header 和 Payload 为一次 `write` 调用，并显式执行 `flush`。
    - 前端 `onReadyRead` 引入循环读取机制，确保在 TCP 分包情况下也能凑满完整的协议块。

### B. 协议层级数据展示 (Deep Diagnosis)
- **GET_DETAIL 稳健性**：后端 `GET_DETAIL` 处理函数现在即使在索引缺失时也会回送空响应，防止前端 UI 陷入永久等待。
- **详情缓存机制**：前端 `packetDetailReceived` 增加缓存逻辑，将后端返回的 JSON 详情存入 `m_tsharkDetailCache`，实现协议层级展示的“二次点击瞬开”。

### C. 数据一致性对齐
- **类型匹配修复**：修复了 `pps` 字段在前端解析为 `qint64` 而后端发送 `double` 导致的流错位问题。
- **字段顺序对齐**：统一了前后端 `PacketSummary` 和 `ProbeSummary` 的序列化顺序。

## 7. 丢包可视化改进计划 (Loss Visualization Plan)

为了更直观地体现 30% 等高丢包率对业务的影响，计划实施以下视觉强化措施：

### A. 语义化诊断行 (Network Health Ribbon)
- **视觉带状图**：在 GOP Bar 下方新增独立的一行“网络健康状态带”。
- **定性染色**：
    - **浅绿色**：完整接收的帧。
    - **亮红色**：存在丢包或损坏的帧。
- **文字标签**：在红块内直接标注 `[丢 N 包]`，解决单纯像素点“看不懂”的问题。
- **警示三角**：在丢包位置绘制向上指的红色警示三角，建立底层网络丢包与上层视频帧损坏的物理视觉关联。

### B. 协议层级深度标注
- **RTP 头部增强**：在协议树详情中，显式标注序列号跳变：`Sequence Number: 1234 (Expected: 1230, Missing: 4)`。
- **载荷完整性警告**：对于 FU-A 等分片报文，若检测到分片缺失，在协议树顶部增加 `[⚠️ Incomplete Frame: Slice data truncated due to loss]`。

### C. 业务影响推断
- **花屏风险预测**：若丢失关键 I 帧分片，前端通过气泡或图标提示 `[CRITICAL] I-Frame packet loss detected! Expected video artifacting`。
- **同步验证**：对比视频预览区域的“花屏时刻”与诊断行上的“红块/标签”是否完全同步。
