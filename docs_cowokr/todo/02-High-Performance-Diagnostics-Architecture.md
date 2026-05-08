# RTSP Analyzer 高性能深度诊断架构方案 (High-Performance Diagnostics)

针对项目在 IPC 深度诊断功能上的扩展需求，本报告提出了一套基于“计算下沉后端、前端极简呈现”的高性能架构方案，旨在确保在处理高频、大数据量码流时前端 UI 依然能够保持极致流畅。

---

## 1. 核心设计思想：计算下沉 (Offloading)

为了规避前端 UI 线程被每秒数千次的 RTP 信号或复杂的比特流解析所阻塞，系统采用以下分工：

- **后端探测器 (RTSPProbe - back)**: 承担所有“重体力活”。包括比特流深度解析、滑动窗口统计、安全指纹碰撞等。
- **前端分析器 (RTSP-Analyzer)**: 仅负责“状态呈现”。通过订阅后端推送的低频、结构化“结论数据”进行 UI 渲染。

---

## 2. 扩展 Tab 功能的技术实现路线

### 2.1 Tab: 「SPS/PPS 结构透视」
*   **后端实现**:
    *   在 `TSharkParserWorker` 捕获到 NALU 7 (SPS) 或 33 (VPS) 时，调用后端 C++ 的 `BitstreamReader`（或 FFmpeg `libavcodec`）。
    *   利用 **Exp-Golomb（指数哥伦布）** 算法解码出 Profile, Level, Max Ref Frames 等。
    *   将结果打包为 `MetadataPacket` 结构体发送。
*   **前端展示**:
    *   接收结构化数据，使用 `QTreeWidget` 以属性树形式展示。
    *   **性能保证**: SPS 仅在参数变更时发送一次，前端渲染开销几乎为零。

### 2.2 Tab: 「播放缓冲/时钟偏移模拟」
*   **后端实现**:
    *   后端维护一个 **De-jitter Buffer 仿真状态机**。
    *   实时计算：`Delta = (Media_Timestamp - Wall_clock_Time)`。
    *   **流量控制**: 每 200ms-500ms（而不是每个包）生成一个“水位快照”。
*   **前端展示**:
    *   **QCustomPlot (OpenGL)**: 使用 `chart->setOpenGl(true)` 开启 GPU 硬件加速绘图。
    *   绘制水位波动曲线和时钟偏移斜率。
    *   **性能保证**: 利用 GPU 渲染海量历史数据点，避免 CPU 绘图导致的界面掉帧。

### 2.3 Tab: 「认证与安全深度审计」
*   **后端实现**:
    *   拦截 `401 Unauthorized` 报文，解析 `WWW-Authenticate` 头部。
    *   使用 `QCryptographicHash` 后端自动验证 MD5/SHA 摘要的合法性。
    *   如果是 RTSPS，由后端通过 `QSslSocket` 直接提取证书链和握手信息。
*   **前端展示**:
    *   使用 `QTableWidget` 展示认证交互明细。
    *   **性能保证**: 信令交互频率极低，对 UI 无性能压力。

---

## 3. 高性能通信机制 (Probe Communication)

### 3.1 专家模式订阅机制
为了节省后端不必要的 CPU 开销，系统采用“按需开启”策略：
1.  **静默状态**: 后端仅进行基础协议分布统计。
2.  **激活专家模式**: 当用户切换到深度诊断 Tab 时，前端发送 `START_DEEP_INSPECTION` 指令。
3.  **结论推送**: 后端开启深度解析流水线，仅推送解析后的“结构化快照”。

### 3.2 大数据量报文加载
针对“专家级原始分析”中的报文列表：
- **延迟加载 (canFetchMore)**: 前端不一次性加载所有报文。
- **虚拟滚动**: 仅渲染当前屏幕可见的几十行数据，确保内存占用不随分析时长无限制增长。

---

## 4. 整体架构流程图

```text
[IPC 摄像头] --(RTP/RTSP 原始流量)--> [RTSPProbe 后端]
                                       |
                                       |-- [Bitstream Parser] -> 提取 SPS 细节
                                       |-- [Buffer Emulator]  -> 计算 Jitter 水位
                                       |-- [Auth Engine]     -> 验证签名合规性
                                       |
               <--(低频、结构化 QDataStream)--
                                       |
[RTSP-Analyzer 前端] ------------------+
    |
    |-- [UI 线程] : 极速响应用户交互
    |-- [GPU 渲染] : QCustomPlot 平滑显示曲线
```

---

## 5. 结论

通过上述“后端重、前端轻”的架构设计，项目能够完美平衡 **深度诊断的专业性** 与 **UI 交互的流畅性**。该方案不仅适合作为 IPC 故障排查工具，更是高性能流媒体 C++ 开发的最佳实践范例。
